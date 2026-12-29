//
//  Copyright (C) 2026  Nick Gasson
//
//  This program is free software: you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, either version 3 of the License, or
//  (at your option) any later version.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
#include "vhpi_test.h"

#include <stdbool.h>
#include <stdlib.h>

// Callbacks which are registered and removed while the simulation runs

static bool started = false, ended = false;
static int num_steps = 0, num_cycles = 0, num_ends = 0, num_procs = 0;
static vhpiHandleT cycle_handle = NULL;

static void start_of_next_cycle(const vhpiCbDataT *cb_data)
{
   num_cycles++;
}

static void end_of_processes(const vhpiCbDataT *cb_data)
{
   num_procs++;
}

static void end_of_time_step(const vhpiCbDataT *cb_data)
{
   num_ends++;
}

static vhpiHandleT add_callback(int reason, void (*fn)(const vhpiCbDataT *),
                                int flags)
{
   vhpiCbDataT cb_data = {
      .reason = reason,
      .cb_rtn = fn,
   };
   vhpiHandleT handle = vhpi_register_cb(&cb_data, flags);
   check_error();
   return handle;
}

static void next_time_step(const vhpiCbDataT *cb_data)
{
   switch (++num_steps) {
   case 2:
      cycle_handle = add_callback(vhpiCbRepStartOfNextCycle,
                                  start_of_next_cycle, vhpiReturnCb);
      add_callback(vhpiCbEndOfTimeStep, end_of_time_step, 0);
      break;
   case 3:
      // Called in both cycles of the second time step
      vhpi_printf("num_cycles = %d", num_cycles);
      fail_unless(num_cycles == 2);
      vhpi_remove_cb(cycle_handle);
      check_error();
      break;
   case 4:
      fail_unless(num_cycles == 2);
      fail_unless(num_ends == 1);
      add_callback(vhpiCbStartOfNextCycle, start_of_next_cycle, 0);
      add_callback(vhpiCbRepEndOfTimeStep, end_of_time_step, 0);
      add_callback(vhpiCbRepEndOfProcesses, end_of_processes, 0);
      break;
   }

   // The callback is called once for each registration
   add_callback(vhpiCbNextTimeStep, next_time_step, 0);
}

static void start_of_sim(const vhpiCbDataT *cb_data)
{
   started = true;
   add_callback(vhpiCbNextTimeStep, next_time_step, 0);
}

static void end_of_sim(const vhpiCbDataT *cb_data)
{
   ended = true;

   // Including the time step at 0 ns

   vhpi_printf("steps %d cycles %d ends %d procs %d", num_steps, num_cycles,
               num_ends, num_procs);

   fail_unless(num_steps == 6);
   fail_unless(num_cycles == 3);
   fail_unless(num_ends == 4);
   fail_unless(num_procs == 6);
}

static void check_end_of_sim_called(void)
{
   if (started)
      fail_unless(ended);
}

void vhpi38_startup(void)
{
   add_callback(vhpiCbStartOfSimulation, start_of_sim, 0);
   add_callback(vhpiCbEndOfSimulation, end_of_sim, 0);

   atexit(check_end_of_sim_called);
}
