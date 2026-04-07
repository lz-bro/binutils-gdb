/* Copyright (C) 2026 Free Software Foundation, Inc.
   Contributed by Spacemit Ltd.

   This file is part of GDB.

   This program is free software; you can redistribute it and/or modify
   it under the terms of the GNU General Public License as published by
   the Free Software Foundation; either version 3 of the License, or
   (at your option) any later version.

   This program is distributed in the hope that it will be useful,
   but WITHOUT ANY WARRANTY; without even the implied warranty of
   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
   GNU General Public License for more details.

   You should have received a copy of the GNU General Public License
   along with this program.  If not, see <http://www.gnu.org/licenses/>. */

#include "gdbsupport/break-common.h"
#include "gdbsupport/common-regcache.h"
#include "nat/linux-nat.h"
#include "riscv-linux-hw-point.h"

#include <sys/uio.h>

/* The order in which <sys/ptrace.h> and <asm/ptrace.h> are included
   can be important.  <sys/ptrace.h> often declares various PTRACE_*
   enums.  <asm/ptrace.h> often defines preprocessor constants for
   these very same symbols.  When that's the case, build errors will
   result when <asm/ptrace.h> is included before <sys/ptrace.h>.  */

#include <sys/ptrace.h>
#include <asm/ptrace.h>

#include "elf/common.h"

/* Hash table storing per-process data.  We don't bind this to a
   per-inferior registry because of targets like x86 GNU/Linux that
   need to keep track of processes that aren't bound to any inferior
   (e.g., fork children, checkpoints).  */

static std::unordered_map<pid_t, riscv_debug_reg_state>
riscv_debug_process_state;

/* See riscv-linux-hw-point.h  */

/* Helper for riscv_notify_debug_reg_change.  Records the
   information about the change of one hardware breakpoint/watchpoint
   setting for the thread LWP.
   N.B.  The actual updating of hardware debug registers is not
   carried out until the moment the thread is resumed.  */

static int
riscv_dr_change_callback (struct lwp_info *lwp, unsigned int idx)
{
  int tid = ptid_of_lwp (lwp).lwp ();
  struct arch_lwp_info *info = lwp_arch_private_info (lwp);
  dr_changed_t *dr_changed_ptr;
  dr_changed_t dr_changed;

  if (info == NULL)
    {
      info = XCNEW (struct arch_lwp_info);
      lwp_set_arch_private_info (lwp, info);
    }

  if (show_debug_regs)
    {
      debug_printf ("riscv_dr_change_callback: \n\tOn entry:\n");
      debug_printf ("\ttid%d, dr_changed_hwbp=0x%s\n", tid,
		    phex (info->dr_changed_hwbp, 8));
    }

  dr_changed_ptr = &info->dr_changed_hwbp;
  dr_changed = *dr_changed_ptr;

  gdb_assert (idx >= 0 && idx <= riscv_num_hwbp_regs);

  /* The actual update is done later just before resuming the lwp,
     we just mark that one register pair needs updating.  */
  DR_MARK_N_CHANGED (dr_changed, idx);
  *dr_changed_ptr = dr_changed;

  /* If the lwp isn't stopped, force it to momentarily pause, so
     we can update its debug registers.  */
  if (!lwp_is_stopped (lwp))
    linux_stop_lwp (lwp);

  if (show_debug_regs)
    {
      debug_printf ("\tOn exit:\n\ttid%d, dr_changed_hwbp=0x%s\n", tid,
		    phex (info->dr_changed_hwbp, 8));
    }

  return 0;
}

/* Notify each thread that their IDXth breakpoint/watchpoint register
   pair needs to be updated.  The message will be recorded in each
   thread's arch-specific data area, the actual updating will be done
   when the thread is resumed.  */

void
riscv_notify_debug_reg_change (ptid_t ptid, unsigned int idx)
{
  ptid_t pid_ptid = ptid_t (ptid.pid ());

  iterate_over_lwps (pid_ptid, [=] (struct lwp_info *info)
			       {
				 return riscv_dr_change_callback (info,
								  idx);
			       });
}

/*   */
static unsigned int
riscv_hwbp_type (unsigned int type)
{
  switch (type)
    {
    case hw_execute:
      return RISCV_HW_EXECUTE;
    case hw_read:
      return RISCV_HW_READ;
    case hw_write:
      return RISCV_HW_WRITE;
    case hw_access:
      return RISCV_HW_ACCESS;
    }

  gdb_assert_not_reached ("unexpected hwbp type");
}

/* Call ptrace to set the thread TID's hardware breakpoint/watchpoint
   registers with data from *STATE.  */

void
riscv_linux_set_debug_regs (struct riscv_debug_reg_state *state,
			    int tid)
{
  int i, count;
  struct iovec iov;
  struct riscv_hwdebug_state regs;

  memset (&regs, 0, sizeof (regs));
  iov.iov_base = &regs;
  count = riscv_num_hwbp_regs;

  if (count == 0)
    return;

  iov.iov_len = (offsetof (struct riscv_hwdebug_state, dbg_regs)
		 + count * sizeof (regs.dbg_regs[0]));
  for (i = 0; i < count; i++)
    {
      regs.dbg_regs[i].addr = state->dr_addr_hwbp[i];
      regs.dbg_regs[i].type = riscv_hwbp_type(state->dr_type_hwbp[i]);
      regs.dbg_regs[i].len = state->dr_len_hwbp[i];
    }

  if (ptrace(PTRACE_SETREGSET, tid, NT_RISCV_HW_BREAK, (void *) &iov))
    {
      if (errno == EINVAL)
	error (_("Invalid argument setting hardware debug registers"));
      else
	error (_("Unexpected error setting hardware debug registers"));
    }
}

/* Get the hardware debug register capacity information from the
   process represented by TID.  */

void
riscv_linux_get_debug_reg_capacity (int tid)
{
  struct iovec iov;
  struct riscv_hwdebug_state dbg_state;
  int result;
  iov.iov_base = &dbg_state;
  iov.iov_len = sizeof (dbg_state);

  /* Get hardware breakpoint/watchpoint register info.  */
  result = ptrace (PTRACE_GETREGSET, tid, NT_RISCV_HW_BREAK, &iov);

  if (result == 0)
    {
      riscv_num_hwbp_regs = RISCV_DEBUG_NUM_SLOTS (dbg_state.dbg_info);
      if (riscv_num_hwbp_regs > RISCV_HWBP_MAX_NUM)
	{
	  warning (_("Unexpected number of hardware breakpoint/watchpoint"
		     " registers reported by ptrace, got %d, expected %d."),
		   riscv_num_hwbp_regs, RISCV_HWBP_MAX_NUM);
	  riscv_num_hwbp_regs = RISCV_HWBP_MAX_NUM;
	}
    }
  else
    {
      warning (_("Unable to determine the number of hardware"
		 " breakpoints/watchpoints available."));
      riscv_num_hwbp_regs = 0;
    }
}

/* Return the debug register state for process PID.  If no existing
   state is found for this process, return nullptr.  */

struct riscv_debug_reg_state *
riscv_lookup_debug_reg_state (pid_t pid)
{
  auto it = riscv_debug_process_state.find (pid);
  if (it != riscv_debug_process_state.end ())
    return &it->second;

  return nullptr;
}

/* Return the debug register state for process PID.  If no existing
   state is found for this process, create new state.  */

struct riscv_debug_reg_state *
riscv_get_debug_reg_state (pid_t pid)
{
  return &riscv_debug_process_state[pid];
}

/* Remove any existing per-process debug state for process PID.  */

void
riscv_remove_debug_reg_state (pid_t pid)
{
  riscv_debug_process_state.erase (pid);
}
