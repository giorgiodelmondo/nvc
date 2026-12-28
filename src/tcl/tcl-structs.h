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

#ifndef _TCL_STRUCTS_H
#define _TCL_STRUCTS_H

#include "jit/jit.h"
#include "rt/printer.h"
#include "tcl/tcl-priv.h"
#include "tcl/tcl-shell.h"

typedef struct {
   const char     *name;
   Tcl_ObjCmdProc *fn;
   const char     *help;
} shell_cmd_t;

typedef enum {
   SHELL_SIGNAL,
   SHELL_REGION,
   SHELL_VALUE,
} object_kind_t;

typedef struct {
   object_kind_t kind;
   ident_t       name;
   ident_t       path;
} shell_object_t;

typedef struct {
   shell_object_t  obj;
   rt_signal_t    *signal;
   tree_t          where;     // Differs from the signal for an alias
   rt_scope_t     *scope;
   unsigned        offset;    // Part of the signal an alias stands for
   tree_t          port;
   vlog_node_t     vport;     // Port of a Verilog instance
   rt_watch_t     *watch;
   tcl_shell_t    *owner;
} shell_signal_t;

typedef enum {
   KIND_SIGNAL     = (1 << 0),
   KIND_PORT       = (1 << 1),
   KIND_GENERIC    = (1 << 2),
   KIND_CONSTANT   = (1 << 3),
   KIND_PARAMETER  = (1 << 4),
   KIND_LOCALPARAM = (1 << 5),
   KIND_VARIABLE   = (1 << 6),
} shell_kind_t;

// Generic, constant, parameter or variable
typedef struct {
   shell_object_t  obj;
   shell_kind_t    kind;
   rt_scope_t     *scope;
   rt_proc_t      *proc;     // NULL if declared in a region
   tree_t          decl;     // NULL for a Verilog declaration
   vlog_node_t     vlog;
   ptrdiff_t       offset;   // Location in the frame or negative
} shell_value_t;

typedef struct {
   shell_object_t  obj;
   rt_scope_t     *scope;
   unsigned        first;    // Signals declared in this region
   unsigned        count;
   unsigned        next;     // Next region that is not inside this one
   shell_value_t  *values;   // Created when first needed
   unsigned        nvalues;
   bool            scanned;
} shell_region_t;

typedef struct {
   unsigned  id;
   uint64_t  when;
} shell_break_t;

typedef struct {
   unsigned  id;
   char     *file;
   unsigned  line;
   unsigned  hits;
   Tcl_Obj  *command;
   cond_t   *cond;       // NULL to stop every time
   char     *text;       // Source text of the condition
   unsigned  stop_hits;  // Stop from this hit on
} shell_line_break_t;

typedef struct {
   unsigned  id;
   char     *label;
   char     *text;
   cond_t   *cond;
   Tcl_Obj  *script;     // NULL to end the run
   unsigned  hits;
   bool      last;       // Value after the previous cycle
   bool      fired;
} shell_when_t;

typedef enum {
   FLUSH_FULL,
   FLUSH_LINE,
   FLUSH_ALWAYS,
} shell_flush_t;

typedef struct {
   FILE          *file;
   Tcl_Channel    channel;
   shell_flush_t  flush;
} shell_stdio_t;

typedef enum {
   STEP_NONE,
   STEP_INTO,
   STEP_OVER,
   STEP_OUT,
} shell_step_t;

typedef struct {
   jit_stack_trace_t *stack;
   rt_proc_t         *proc;
   unsigned           id;
   int                depth;
   bool               systask;
} shell_stop_t;

typedef struct {
   unsigned  signal;   // Index into the signals array
   unsigned  offset;
   unsigned  width;
   uint8_t  *value;    // NULL if values are given for later times
   char     *name;
   bool      listed;
   rt_stimulus_t *stimulus;
} shell_force_t;

typedef enum {
   RESTART_PENDING = (1 << 0),
   RESTART_NOFORCE = (1 << 1),
   RESTART_NOBREAK = (1 << 2),
} shell_restart_t;

typedef char *(*get_line_fn_t)(tcl_shell_t *);

typedef struct _tcl_shell {
   char            *prompt;
   Tcl_Interp      *interp;
   shell_cmd_t     *cmds;
   size_t           ncmds;
   size_t           cmdalloc;
   rt_model_t      *model;
   wave_dumper_t   *dumper;
   tree_t           top;
   rt_scope_t      *root;
   shell_signal_t  *signals;
   unsigned         nsignals;
   unsigned         allsignals;    // With those outside of the root region
   shell_region_t  *regions;
   unsigned         nregions;
   unsigned         allregions;
   hash_t          *namemap;
   hash_t          *foldmap;       // Paths that are not in lower case
   jit_t           *jit;
   int64_t          now_var;
   unsigned         deltas_var;
   int              interactive_var;
   printer_t       *printer;
   get_line_fn_t    getline;
   shell_handler_t  handler;
   bool             quit;
   shell_break_t   *breaks;
   unsigned         nbreaks;
   unsigned         breakalloc;
   unsigned         nextbreak;
   char            *datadir;
   shell_line_break_t *lbreaks;
   unsigned            nlbreaks;
   unsigned            lbreakalloc;
   shell_stop_t       *stopped;
   bool                resume;
   bool                json_result;
   shell_step_t        step;
   rt_proc_t          *step_proc;
   int                 step_depth;
   Tcl_Obj            *step_command;
   ihash_t            *prochandles;
   shell_force_t      *forces;
   unsigned            nforces;
   unsigned            forcealloc;
   unsigned            restart;
   int                 exit_status;
   uint64_t            run_stop;
   bool                debugging;
   bool                breakable;
   bool                evaluating;    // Between the prompts or in a script
   Tcl_AsyncHandler    interrupt;
   unsigned            break_requests;
   shell_when_t       *whens;
   unsigned            nwhens;
   unsigned            whenalloc;
   unsigned            in_script;     // Condition that runs its script
   unsigned            when_stop;     // Condition that ended the run
   char               *when_text;
   const char         *script_text;
   Tcl_CmdInfo         hooks[4];      // Commands of Tcl before the change
} tcl_shell_t;

#endif  // _TCL_STRUCTS_H
