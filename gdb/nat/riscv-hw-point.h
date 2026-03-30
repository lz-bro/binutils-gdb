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
   along with this program.  If not, see <http://www.gnu.org/licenses/>. */

#ifndef GDB_NAT_RISCV_HW_POINT_H
#define GDB_NAT_RISCV_HW_POINT_H

/* Macro definitions, data structures, and code for the hardware
   breakpoint and hardware watchpoint support follow.  We use the
   following abbreviations throughout the code:

   hw - hardware
   bp - breakpoint
   wp - watchpoint  */

/* Maximum number of hardware breakpoint + watchpoint registers. */

#define RISCV_HWBP_MAX_NUM 16


/* Structure for managing the hardware breakpoint/watchpoint resources.
   DR_ADDR_* stores the address, DR_CTRL_* stores the control register
   content, and DR_REF_COUNT_* counts the numbers of references to the
   corresponding hwbp, by which way the limited hardware resources are
   not wasted on duplicated bp/wp settings (though so far gdb has done
   a good job by not sending duplicated bp/wp requests).  */

struct riscv_debug_reg_state
{
  /* hardware/hardware breakpoint */
  CORE_ADDR dr_addr_hwbp[RISCV_HWBP_MAX_NUM];
  unsigned int dr_type_hwbp[RISCV_HWBP_MAX_NUM];
  unsigned int dr_len_hwbp[RISCV_HWBP_MAX_NUM];
  unsigned int dr_ref_count_hwbp[RISCV_HWBP_MAX_NUM];
};

extern int riscv_num_hwbp_regs;

/* Invoked when IDXth breakpoint/watchpoint register pair needs to be
   updated.  */

void riscv_notify_debug_reg_change (ptid_t ptid, unsigned int idx);


/* Handle insertion or removal of a hardware breakpoint/watchpoint.
   If IS_INSERT is 1, insert the point; otherwise remove it.
   Return TRUE if the operation succeeds.  */

bool riscv_handle_point (enum target_hw_bp_type type, CORE_ADDR addr,
			 int len, int is_insert, ptid_t ptid,
			 struct riscv_debug_reg_state *state);

/* Return TRUE if there are any hardware breakpoints/watchpoints.  */

bool riscv_any_set_debug_regs_state (riscv_debug_reg_state *state);

/* Print the values of the cached breakpoint/watchpoint registers.  */

void riscv_show_debug_reg_state (struct riscv_debug_reg_state *state,
				 const char *func, CORE_ADDR addr,
				 int len, enum target_hw_bp_type type);

/* Return true if we can watch a memory region that starts address
   ADDR and whose length is LEN in bytes.  */

int riscv_region_ok_for_watchpoint (CORE_ADDR addr, int len);

/* Helper for the "stopped_data_address/low_stopped_data_address" target
   method.  Returns TRUE if a hardware watchpoint trap at ADDR_TRAP matches
   a set watchpoint.  The address of the matched watchpoint is returned in
   *ADDR_P.  */

bool riscv_stopped_data_address (const struct riscv_debug_reg_state *state,
				 CORE_ADDR addr_trap, CORE_ADDR *addr_p);

#endif /* GDB_NAT_RISCV_HW_POINT_H */
