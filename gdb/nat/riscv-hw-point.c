/* Copyright (C) 2026 Free Software Foundation, Inc.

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
   along with this program.  If not, see <http://www.gnu.org/licenses/>.  */

#include "gdbsupport/break-common.h"
#include "gdbsupport/common-regcache.h"
#include "riscv-hw-point.h"
#include "riscv-linux-hw-point.h"

/* Number of hardware breakpoints/watchpoints the target supports.
   They are initialized with values obtained via ptrace.  */

int riscv_num_hwbp_regs;

/* Record the insertion of one breakpoint/watchpoint, as represented by
   ADDR, TYPE and LEN, in the process' arch-specific data area *STATE.
   Return TRUE if the operation succeeds.  */

static bool
riscv_dr_state_insert_one_point (ptid_t ptid,
				 struct riscv_debug_reg_state *state,
				 enum target_hw_bp_type type, CORE_ADDR addr,
				 int len)
{
  int i, idx, num_regs;
  unsigned int *dr_type_p, *dr_len_p, *dr_ref_count;
  CORE_ADDR *dr_addr_p;

  /* Set up state pointers.  */
  num_regs = riscv_num_hwbp_regs;
  dr_addr_p = state->dr_addr_hwbp;
  dr_type_p = state->dr_type_hwbp;
  dr_len_p = state->dr_len_hwbp;
  dr_ref_count = state->dr_ref_count_hwbp;

  /* Find an existing or free register in our cache.  */
  idx = -1;
  for (i = 0; i < num_regs; ++i)
    {
      if (dr_ref_count[i] == 0)
	{
	  idx = i;
	  /* no break; continue hunting for an exising one.  */
	}
      else if (dr_addr_p[i] == addr && dr_type_p[i] == type
	       && dr_len_p[i]  == len)
	{
	  idx = i;
	  break;
	}
    }

  /* No space.  */
  if (idx == -1)
    return false;

  /* Update our cache.  */
  if (dr_ref_count[idx] == 0)
    {
      /* new entry  */
      dr_addr_p[idx] = addr;
      dr_type_p[idx] = type;
      dr_len_p[idx] = len;
      dr_ref_count[idx] = 1;

      /* Notify the change.  */
      riscv_notify_debug_reg_change (ptid, idx);
    }
  else
    {
      /* existing entry  */
      dr_ref_count[idx]++;
    }

  return true;
}

/* Record the removal of one breakpoint/watchpoint, as represented by
   ADDR, TYPE and LEN, in the process' arch-specific data area *STATE.
   Return TRUE if the operation succeeds.  */

static bool
riscv_dr_state_remove_one_point (ptid_t ptid,
				 struct riscv_debug_reg_state *state,
				 enum target_hw_bp_type type, CORE_ADDR addr,
				 int len)
{
  int i, num_regs;
  unsigned int *dr_type_p, *dr_len_p, *dr_ref_count;
  CORE_ADDR *dr_addr_p;

  /* Set up state pointers.  */
  num_regs = riscv_num_hwbp_regs;
  dr_addr_p = state->dr_addr_hwbp;
  dr_type_p = state->dr_type_hwbp;
  dr_len_p = state->dr_len_hwbp;
  dr_ref_count = state->dr_ref_count_hwbp;

  /* Find the entry that matches the ADDR, TYPE and LEN.  */
  for (i = 0; i < num_regs; ++i)
    if (dr_addr_p[i] == addr && dr_type_p[i] == type &&
	dr_len_p[i]  == len)
      {
	gdb_assert (dr_ref_count[i] != 0);
	break;
      }

  /* Not found.  */
  if (i == num_regs)
    return false;

  /* Clear our cache.  */
  if (--dr_ref_count[i] == 0)
    {
      dr_addr_p[i] = 0;
      dr_type_p[i] = 0;
      dr_len_p[i] = 0;

      /* Notify the change.  */
      riscv_notify_debug_reg_change (ptid, i);
    }

  return true;
}

/* Handle insertion or removal of a hardware breakpoint/watchpoint.
   If IS_INSERT is 1, insert the point; otherwise remove it.
   Return TRUE if the operation succeeds.  */

bool
riscv_handle_point (enum target_hw_bp_type type, CORE_ADDR addr,
		    int len, int is_insert, ptid_t ptid,
		    struct riscv_debug_reg_state *state)
{
  if (is_insert)
    return riscv_dr_state_insert_one_point (ptid, state, type, addr, len);
  else
    return riscv_dr_state_remove_one_point (ptid, state, type, addr, len);
}

/* Return TRUE if there are any hardware breakpoints/watchpoints.  */

bool
riscv_any_set_debug_regs_state (riscv_debug_reg_state *state)
{
  int count = riscv_num_hwbp_regs;
  if (count == 0)
    return false;

  const CORE_ADDR *addr = state->dr_addr_hwbp;
  const unsigned int *len = state->dr_len_hwbp;

  for (int i = 0; i < count; i++)
    if (addr[i] != 0 || len[i] != 0)
      return true;

  return false;
}

/* Print the values of the cached breakpoint/watchpoint registers.  */

void
riscv_show_debug_reg_state (struct riscv_debug_reg_state *state,
			    const char *func, CORE_ADDR addr,
			    int len, enum target_hw_bp_type type)
{
  debug_printf ("%s", func);
  if (addr != 0 || len != 0)
    debug_printf (" (addr=0x%08lx, len=%d, type=%s)",
		  (unsigned long) addr, len,
		  type == hw_write ? "hw-write-watchpoint"
		  : (type == hw_read ? "hw-read-watchpoint"
		     : (type == hw_access ? "hw-access-watchpoint"
			: (type == hw_execute ? "hw-breakpoint"
			   : "??unknown??"))));
  debug_printf (":\n");

  debug_printf ("\tHWPOINTs:\n");
  for (int i = 0; i < riscv_num_hwbp_regs; i++)
    debug_printf ("\t%cP%d: addr=%s, len=%d, type=%s, ref.count=%d\n",
		  state->dr_type_hwbp[i] == hw_execute ? 'B' : 'W',
		  i, core_addr_to_string_nz (state->dr_addr_hwbp[i]),
		  state->dr_len_hwbp[i],
		  type == hw_write ? "hw-write-watchpoint"
		  : (type == hw_read ? "hw-read-watchpoint"
		     : (type == hw_access ? "hw-access-watchpoint"
			: (type == hw_execute ? "hw-breakpoint"
			   : "??unknown??"))),
		  state->dr_ref_count_hwbp[i]);
}

/* Return true if we can watch a memory region that starts address
   ADDR and whose length is LEN in bytes.  */

int
riscv_region_ok_for_watchpoint (CORE_ADDR addr, int len)
{
  /* Can not set watchpoints for zero or negative lengths.  */
  if (len <= 0)
    return 0;

  /* Must have hardware watchpoint debug register(s).  */
  if (riscv_num_hwbp_regs == 0)
    return 0;

  return 1;
}

/* Helper for the "stopped_data_address/low_stopped_data_address" target
   method.  Returns TRUE if a hardware watchpoint trap at ADDR_TRAP matches
   a set watchpoint.  The address of the matched watchpoint is returned in
   *ADDR_P.  */

bool
riscv_stopped_data_address (const struct riscv_debug_reg_state *state,
			    CORE_ADDR addr_trap, CORE_ADDR *addr_p)
{
  for (int i = 0; i < riscv_num_hwbp_regs; i++)
    {
      const CORE_ADDR addr = state->dr_addr_hwbp[i];
      if (state->dr_ref_count_hwbp[i]
	  && addr_trap == addr
	  && state->dr_type_hwbp[i] != hw_execute)
	{
	  *addr_p = addr;
	  return true;
	}
    }

  return false;
}
