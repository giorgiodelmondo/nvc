//
//  Copyright (C) 2011-2025  Nick Gasson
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

#include "util.h"
#include "array.h"
#include "common.h"
#include "diag.h"
#include "hash.h"
#include "jit/jit-ffi.h"
#include "jit/jit-layout.h"
#include "lib.h"
#include "mask.h"
#include "printf.h"
#include "rt/assert.h"
#include "rt/model.h"
#include "rt/structs.h"
#include "rt/varray.h"
#include "rt/vstring.h"
#include "rt/wave.h"
#include "tcl/tcl-cond.h"
#include "tcl/tcl-priv.h"
#include "tcl/tcl-shell.h"
#include "tcl/tcl-structs.h"
#include "thread.h"
#include "tree.h"
#include "type.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-number.h"
#include "vlog/vlog-util.h"

#include <assert.h>
#include <float.h>
#include <errno.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <readline/readline.h>
#include <readline/history.h>

#ifdef __MINGW32__
#include <fcntl.h>
#include <io.h>
#endif

#define TIME_BUFSZ 32

static __thread tcl_shell_t *rl_shell = NULL;

__attribute__((format(printf, 2, 3)))
int tcl_error(tcl_shell_t *sh, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);

   LOCAL_TEXT_BUF tb = tb_new();
   ostream_t os = { tb_ostream_write, tb, CHARSET_UTF8 };
   if (color_terminal())
      os.flags |= OS_COLOR;
   nvc_vfprintf(&os, fmt, ap);

   va_end(ap);

   Tcl_SetObjResult(sh->interp, Tcl_NewStringObj(tb_get(tb), tb_len(tb)));
   return TCL_ERROR;
}

static void tcl_dict_put(tcl_shell_t *sh, Tcl_Obj *dict, const char *key,
                         Tcl_Obj *value)
{
   Tcl_DictObjPut(sh->interp, dict, Tcl_NewStringObj(key, -1), value);
}

static Tcl_Obj *tcl_ident_string(ident_t ident)
{
   return Tcl_NewStringObj(istr(ident), ident_len(ident));
}

// Version of the reply schema produced by the -json option of the shell
// commands.  Increment when an existing field changes meaning or is removed.
#define JSON_VERSION 1

static void json_string(text_buf_t *tb, const char *str, size_t len)
{
   tb_append(tb, '"');

   for (const char *p = str; p < str + len; p++) {
      switch (*p) {
      case '"':  tb_cat(tb, "\\\""); break;
      case '\\': tb_cat(tb, "\\\\"); break;
      case '\n': tb_cat(tb, "\\n"); break;
      case '\r': tb_cat(tb, "\\r"); break;
      case '\t': tb_cat(tb, "\\t"); break;
      default:
         if ((unsigned char)*p < 0x20)
            tb_printf(tb, "\\u%04x", *p);
         else
            tb_append(tb, *p);
      }
   }

   tb_append(tb, '"');
}

static void json_begin(text_buf_t *tb)
{
   tb_printf(tb, "{\"v\":%d", JSON_VERSION);
}

static void json_key(text_buf_t *tb, const char *key)
{
   tb_append(tb, ',');
   json_string(tb, key, strlen(key));
   tb_append(tb, ':');
}

static void json_now(tcl_shell_t *sh, text_buf_t *tb)
{
   tb_printf(tb, ",\"now\":%"PRIi64",\"delta\":%u", sh->now_var,
             sh->deltas_var);
}

static int json_reply(tcl_shell_t *sh, text_buf_t *tb)
{
   tb_append(tb, '}');
   Tcl_SetObjResult(sh->interp, Tcl_NewStringObj(tb_get(tb), tb_len(tb)));
   return TCL_OK;
}

static void json_dict(tcl_shell_t *sh, text_buf_t *tb, Tcl_Obj *dict)
{
   // All values are strings
   tb_append(tb, '{');

   Tcl_DictSearch search;
   Tcl_Obj *key, *value;
   int done;
   if (Tcl_DictObjFirst(sh->interp, dict, &search, &key, &value, &done)
       == TCL_OK) {
      for (bool first = true; !done; first = false) {
         if (!first)
            tb_append(tb, ',');

         Tcl_Size klen, vlen;
         const char *kstr = Tcl_GetStringFromObj(key, &klen);
         const char *vstr = Tcl_GetStringFromObj(value, &vlen);
         json_string(tb, kstr, klen);
         tb_append(tb, ':');
         json_string(tb, vstr, vlen);

         Tcl_DictObjNext(&search, &key, &value, &done);
      }
      Tcl_DictObjDone(&search);
   }

   tb_append(tb, '}');
}

static int syntax_error(tcl_shell_t *sh, Tcl_Obj *const objv[])
{
   return tcl_error(sh, "syntax error, enter $bold$help %s$$ for usage",
                    Tcl_GetString(objv[0]));
}

__attribute__((format(printf, 2, 3)))
static void shell_printf(tcl_shell_t *sh, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);

   if (sh->handler.stdout_write != NULL) {
      ostream_t os = {
         sh->handler.stdout_write,
         sh->handler.context,
         CHARSET_ISO88591,
      };
      nvc_vfprintf(&os, fmt, ap);
   }
   else
      wrapped_vprintf(fmt, ap);

   va_end(ap);
}

static bool shell_has_model(tcl_shell_t *sh)
{
   if (sh->model == NULL) {
      tcl_error(sh, "no simulation loaded, elaborate first with the "
                "$bold$-e$$ command or pass the top-level design unit "
                "as a command line argument");
      return false;
   }

   return true;
}

static void shell_update_now(tcl_shell_t *sh)
{
   sh->now_var = model_now(sh->model, &sh->deltas_var);

   Tcl_UpdateLinkedVar(sh->interp, "now");
   Tcl_UpdateLinkedVar(sh->interp, "deltas");
}

void shell_add_cmd(tcl_shell_t *sh, const char *name, Tcl_ObjCmdProc fn,
                   const char *help)
{
   shell_cmd_t cmd = { name, fn, help };

   if (sh->cmdalloc == sh->ncmds) {
      sh->cmdalloc = MAX(sh->cmdalloc * 2, 16);
      sh->cmds = xrealloc_array(sh->cmds, sh->cmdalloc, sizeof(shell_cmd_t));
   }

   sh->cmds[sh->ncmds++] = cmd;

   Tcl_CreateObjCommand(sh->interp, name, fn, sh, NULL);
}

const char *next_option(int *pos, int objc, Tcl_Obj *const objv[])
{
   if (*pos >= objc)
      return NULL;

   const char *opt = Tcl_GetString(objv[*pos]);
   if (opt[0] != '-')
      return NULL;

   (*pos)++;
   return opt;
}

static shell_object_t *shell_find_element(tcl_shell_t *sh, const char *name,
                                          const char **suffix);
static shell_region_t *shell_named_region(tcl_shell_t *sh, const char *name);

static const char *shell_below_top(tcl_shell_t *sh, const char *name)
{
   // Paths begin below the top level: returns the rest of a path or a
   // pattern with the name of the top level in front, or NULL
   ident_t top = sh->regions->obj.name;
   const size_t len = ident_len(top);

   if (*name == '/')
      name++;

   if (strncasecmp(name, istr(top), len) != 0)
      return NULL;
   else if (name[len] == '\0')
      return "/";
   else
      return name[len] == '/' ? name + len : NULL;
}

static shell_object_t *get_object(tcl_shell_t *sh, const char *name)
{
   const char *suffix;
   shell_object_t *obj = shell_find_element(sh, name, &suffix);
   if (obj == NULL || *suffix != '\0') {
      shell_region_t *r = shell_named_region(sh, name);
      if (r != NULL)
         return &(r->obj);

      tcl_error(sh, "cannot find name '%s'", name);
      return NULL;
   }

   return obj;
}

static bool shell_time_unit(const char *unit, uint64_t *mult)
{
   if      (strcmp(unit, "fs") == 0) *mult = 1;
   else if (strcmp(unit, "ps") == 0) *mult = 1000;
   else if (strcmp(unit, "ns") == 0) *mult = 1000000;
   else if (strcmp(unit, "us") == 0) *mult = 1000000000;
   else if (strcmp(unit, "ms") == 0) *mult = 1000000000000;
   else
      return false;

   return true;
}

static bool shell_parse_time(tcl_shell_t *sh, Tcl_Obj *amount, Tcl_Obj *units,
                             uint64_t *result)
{
   Tcl_WideInt base;
   int error = Tcl_GetWideIntFromObj(sh->interp, amount, &base);
   if (error != TCL_OK || base <= 0) {
      tcl_error(sh, "invalid time");
      return false;
   }

   const char *unit = Tcl_GetString(units);

   uint64_t mult;
   if (!shell_time_unit(unit, &mult)) {
      tcl_error(sh, "invalid time unit %s", unit);
      return false;
   }

   *result = base * mult;
   return true;
}

static bool shell_parse_delay(tcl_shell_t *sh, int *pos, int objc,
                              Tcl_Obj *const objv[], uint64_t *result)
{
   // A time in one word such as {2.5 ns} or 10ns, or with the unit in the
   // next word.  Only zero needs no unit.

   const char *str = Tcl_GetString(objv[(*pos)++]), *p = str;
   while (isspace_iso88591(*p)) p++;

   const char *digits = p;
   while (isdigit_iso88591(*p)) p++;

   const char *frac = p;
   if (p > digits && *p == '.') {
      for (p++; isdigit_iso88591(*p); p++);
   }

   const char *end = p;
   while (isspace_iso88591(*p)) p++;

   if (end == digits) {
      tcl_error(sh, "invalid time '%s'", str);
      return false;
   }

   uint64_t mult;
   if (*p != '\0') {
      if (!shell_time_unit(p, &mult)) {
         tcl_error(sh, "invalid time unit in '%s'", str);
         return false;
      }
   }
   else if (*pos < objc && shell_time_unit(Tcl_GetString(objv[*pos]), &mult))
      (*pos)++;
   else
      mult = 0;

   bool zero = true;
   for (p = digits; p < end; p++)
      zero &= *p == '0' || *p == '.';

   *result = 0;

   if (zero)
      return true;
   else if (mult == 0) {
      tcl_error(sh, "time '%s' has no unit", str);
      return false;
   }

   for (p = digits; p < frac; p++) {
      const uint64_t digit = (*p - '0') * mult;
      if (*result > (TIME_HIGH - digit) / 10) {
         tcl_error(sh, "time '%s' is too large", str);
         return false;
      }
      *result = *result * 10 + digit;
   }

   for (p = frac + 1; p < end; p++) {
      if (mult % 10 == 0)
         *result += (*p - '0') * (mult /= 10);
      else if (*p != '0') {
         tcl_error(sh, "time '%s' is not a multiple of 1 fs", str);
         return false;
      }
   }

   return true;
}

static bool shell_check_breaks(tcl_shell_t *sh, uint64_t stop_time,
                               unsigned *id, uint64_t *when)
{
   // A time breakpoint is reached when all events up to its time have
   // been processed.  Reached breakpoints are deleted and the earliest
   // one is returned.

   const int64_t now = model_now(sh->model, NULL);
   const int64_t next = model_next_time(sh->model);

   bool hit = false;
   for (unsigned i = 0; i < sh->nbreaks; ) {
      shell_break_t *b = &(sh->breaks[i]);

      if (b->when <= stop_time
          && (b->when <= now || (next != TIME_HIGH && b->when < next))) {
         if (!hit || b->when < *when) {
            *id = b->id;
            *when = b->when;
         }
         hit = true;

         sh->breaks[i] = sh->breaks[--sh->nbreaks];
      }
      else
         i++;
   }

   return hit;
}

static uint64_t shell_run_limit(tcl_shell_t *sh)
{
   // A run ends at its own stop time or at the first time breakpoint
   uint64_t stop_time = sh->run_stop;
   for (unsigned i = 0; i < sh->nbreaks; i++)
      stop_time = MIN(stop_time, sh->breaks[i].when);

   return stop_time;
}

static void shell_update_debug_hook(tcl_shell_t *sh);

static void shell_breaks_changed(tcl_shell_t *sh)
{
   // The run suspended in a process stops at the new first breakpoint
   if (sh->stopped != NULL || sh->in_script)
      model_set_run_limit(sh->model, shell_run_limit(sh));

   if (sh->in_script)
      shell_update_debug_hook(sh);   // No process is running
}

static int shell_restart(tcl_shell_t *sh, bool json);

static int shell_run_result(tcl_shell_t *sh, bool json, bool finished,
                            bool interrupted, uint64_t stop_time)
{
   if (sh->restart & RESTART_PENDING)
      return shell_restart(sh, json);   // Entered while stopped

   shell_update_now(sh);

   if (interrupted)
      stop_time = sh->now_var;   // Breakpoints after now were not reached

   unsigned id = 0;
   uint64_t when = 0;
   const char *text = NULL;
   bool hit;
   if (sh->when_stop != 0) {
      // Time breakpoints are left for the next run
      hit = true;
      id = sh->when_stop;
      when = sh->now_var;
      text = sh->when_text;
      sh->when_stop = 0;
   }
   else
      hit = shell_check_breaks(sh, stop_time, &id, &when);

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      tb_printf(tb, ",\"now\":%"PRIi64",\"delta\":%u", sh->now_var,
                sh->deltas_var);
      tb_printf(tb, ",\"status\":\"%s\"",
                hit ? "breakpoint" : finished ? "finished"
                : interrupted ? "interrupted" : "paused");
      if (hit) {
         tb_printf(tb, ",\"breakpoint\":{\"id\":%u,\"time\":%"PRIu64,
                   id, when);
         if (text != NULL) {
            json_key(tb, "when");
            json_string(tb, text, strlen(text));
         }
         tb_append(tb, '}');
      }
      return json_reply(sh, tb);
   }
   else if (hit) {
      char *msg = nvc_asprintf("breakpoint %u at %"PRIu64" fs%s%s", id, when,
                               text ? " when " : "", text ?: "");
      Tcl_SetObjResult(sh->interp, Tcl_NewStringObj(msg, -1));
      free(msg);
   }
   else if (interrupted) {
      char *msg = nvc_asprintf("interrupted at %"PRIi64" fs", sh->now_var);
      Tcl_SetObjResult(sh->interp, Tcl_NewStringObj(msg, -1));
      free(msg);
   }

   return TCL_OK;
}

static void shell_ctrl_c_handler(void *arg)
{
   // Runs in a signal handler or in the console control thread
   tcl_shell_t *sh = arg;

   const bool breakable = relaxed_load(&sh->breakable);

   if (!breakable && !relaxed_load(&sh->evaluating) && sh->interactive_var)
      return;   // Idle at the prompt or stopped in a process
   else if ((!breakable && !relaxed_load(&sh->evaluating))
            || atomic_fetch_add(&sh->break_requests, 1) > 0)
      _exit(130);   // A script reads commands, or a second Ctrl-C
   else if (breakable)
      model_break(sh->model);
   else
      Tcl_AsyncMark(sh->interrupt);
}

static int shell_interrupt_cb(ClientData cd, Tcl_Interp *interp, int code)
{
   // Called by the interpreter after Ctrl-C when it is safe to do so
   tcl_shell_t *sh = cd;

   atomic_store(&sh->break_requests, 0);

   if (!relaxed_load(&sh->evaluating))
      return code;   // The command ended before
   else if (interp == NULL) {
      // Waiting for an event
      Tcl_CancelEval(sh->interp, Tcl_NewStringObj("interrupted", -1), NULL, 0);
      return code;
   }

   Tcl_ResetResult(interp);
   return tcl_error(sh, "interrupted");
}

static bool shell_begin_eval(tcl_shell_t *sh)
{
   const bool nested = relaxed_load(&sh->evaluating);
   if (!nested) {
      if (Tcl_AsyncReady())
         Tcl_AsyncInvoke(sh->interp, TCL_OK);   // Too late for the last one

      atomic_store(&sh->break_requests, 0);
      relaxed_store(&sh->evaluating, true);
   }

   return nested;
}

static void shell_update_status(tcl_shell_t *sh)
{
   // Keep the status if a failure ended the simulation
   const int status = model_stop_status(sh->model);
   if (status != EXIT_SUCCESS)
      sh->exit_status = status;
}

int shell_exit_status(tcl_shell_t *sh)
{
   return sh->exit_status;
}

void shell_finish(tcl_shell_t *sh)
{
   if (sh->model == NULL)
      return;

   jit_reset_exit_status(sh->jit);
   model_finish(sh->model);
   shell_update_status(sh);
}

static bool shell_model_run(tcl_shell_t *sh, uint64_t stop_time)
{
   // This may be the status of a command which failed
   jit_reset_exit_status(sh->jit);

   // Ctrl-C ends the run before the next time step
   atomic_store(&sh->break_requests, 0);
   relaxed_store(&sh->breakable, true);
   model_run(sh->model, stop_time);
   relaxed_store(&sh->breakable, false);
   shell_update_status(sh);

   return model_interrupted(sh->model);
}

static void shell_free_line_break(shell_line_break_t *b)
{
   if (b->command != NULL)
      Tcl_DecrRefCount(b->command);

   cond_free(b->cond);
   free(b->text);
   free(b->file);
}

static bool shell_match_file(const char *pattern, const loc_t *loc)
{
   // The pattern is the whole path or its last components
   const char *path = loc_file_str(loc);
   if (path == NULL)
      return false;

   const size_t plen = strlen(path), len = strlen(pattern);
   if (len == 0 || len > plen)
      return false;

   const char *tail = path + plen - len;
   for (size_t i = 0; i < len; i++) {
      const char a = tail[i], b = pattern[i];
      if ((a == '/' || a == '\\') && (b == '/' || b == '\\'))
         continue;
#ifdef __MINGW32__
      else if (tolower_iso88591(a) != tolower_iso88591(b))
         return false;
#else
      else if (a != b)
         return false;
#endif
   }

   return tail == path || tail[-1] == '/' || tail[-1] == '\\';
}

static rt_proc_t *shell_frame_proc(tcl_shell_t *sh, const jit_frame_t *frame)
{
   // Returns the running process if the frame is the body of a process
   if (sh->prochandles == NULL) {
      sh->prochandles = ihash_new(64);

      for (int i = 0; i < sh->nregions; i++) {
         rt_scope_t *scope = sh->regions[i].scope;
         for (int j = 0; j < scope->procs.count; j++) {
            rt_proc_t *proc = scope->procs.items[j];
            ihash_put(sh->prochandles, proc->closure.handle, proc);
         }
      }
   }

   if (ihash_get(sh->prochandles, frame->handle) == NULL)
      return NULL;

   return get_active_proc();
}

static const char *shell_proc_name(rt_proc_t *proc)
{
   // The process name is its full hierarchical path
   const char *full = istr(ident_downcase(proc->name));
   const char *last = strrchr(full, ':');
   return last != NULL ? last + 1 : full;
}

static void shell_proc_path(tcl_shell_t *sh, rt_proc_t *proc, text_buf_t *tb)
{
   // Same path as the processes command

   for (int i = 0; i < sh->nregions; i++) {
      if (sh->regions[i].scope == proc->scope) {
         tb_istr(tb, sh->regions[i].obj.path);
         break;
      }
   }

   tb_cat(tb, shell_proc_name(proc));
}

static const char *shell_frame_kind(tcl_shell_t *sh, int level,
                                    text_buf_t *name)
{
   const jit_stack_trace_t *stack = sh->stopped->stack;
   const jit_frame_t *frame = &(stack->frames[level]);

   if (level == stack->count - 1) {
      shell_proc_path(sh, sh->stopped->proc, name);
      return "process";
   }

   tree_t tree = frame->object ? tree_from_object(frame->object) : NULL;
   if (tree != NULL) {
      switch (tree_kind(tree)) {
      case T_FUNC_BODY:
      case T_FUNC_DECL:
      case T_FUNC_INST:
         tb_istr(name, ident_downcase(tree_ident(tree)));
         return "function";
      case T_PROC_BODY:
      case T_PROC_DECL:
      case T_PROC_INST:
         tb_istr(name, ident_downcase(tree_ident(tree)));
         return "procedure";
      default:
         break;
      }
   }

   tb_istr(name, frame->symbol);
   return "other";
}

static void shell_frame_json(tcl_shell_t *sh, text_buf_t *tb, int level)
{
   const jit_frame_t *frame = &(sh->stopped->stack->frames[level]);

   LOCAL_TEXT_BUF name = tb_new();
   const char *kind = shell_frame_kind(sh, level, name);
   const char *file = loc_file_str(&(frame->loc));

   tb_printf(tb, "{\"level\":%d,\"kind\":\"%s\",\"name\":", level, kind);
   json_string(tb, tb_get(name), tb_len(name));
   tb_cat(tb, ",\"symbol\":");
   json_string(tb, istr(frame->symbol), ident_len(frame->symbol));
   tb_cat(tb, ",\"file\":");
   if (file != NULL)
      json_string(tb, file, strlen(file));
   else
      tb_cat(tb, "null");
   if (frame->loc.first_line != LINE_INVALID)
      tb_printf(tb, ",\"line\":%u}", frame->loc.first_line);
   else
      tb_cat(tb, ",\"line\":null}");
}

static void shell_stop_reply(tcl_shell_t *sh, text_buf_t *tb)
{
   const shell_stop_t *stop = sh->stopped;
   const jit_frame_t *frame = &(stop->stack->frames[0]);

   LOCAL_TEXT_BUF path = tb_new();
   shell_proc_path(sh, stop->proc, path);

   if (sh->json_result) {
      json_begin(tb);
      tb_printf(tb, ",\"now\":%"PRIi64",\"delta\":%u", sh->now_var,
                sh->deltas_var);
      tb_cat(tb, ",\"status\":\"stopped\",\"stop\":{");
      if (stop->id != 0)
         tb_printf(tb, "\"reason\":\"breakpoint\",\"id\":%u", stop->id);
      else if (stop->systask)
         tb_cat(tb, "\"reason\":\"stop\"");
      else
         tb_cat(tb, "\"reason\":\"step\"");
      tb_cat(tb, ",\"process\":");
      json_string(tb, tb_get(path), tb_len(path));
      tb_cat(tb, ",\"frame\":");
      shell_frame_json(sh, tb, 0);
      tb_cat(tb, "}}");
   }
   else {
      if (stop->id != 0)
         tb_printf(tb, "breakpoint %u", stop->id);
      else if (stop->systask)
         tb_cat(tb, "$stop");
      else
         tb_cat(tb, "stopped");
      tb_printf(tb, " in %s at %s:%u", tb_get(path),
                loc_file_str(&(frame->loc)) ?: "?", frame->loc.first_line);
   }
}

static void shell_cancel_step(tcl_shell_t *sh);
static void shell_stop_process(tcl_shell_t *sh, shell_stop_t *stop,
                               Tcl_Obj *command);

static shell_line_break_t *shell_hit_line(tcl_shell_t *sh, const loc_t *loc,
                                          rt_proc_t *proc,
                                          const jit_stack_trace_t *stack);

static void shell_debug_cb(jit_t *j, const loc_t *loc, int depth, void *ctx)
{
   tcl_shell_t *sh = ctx;

   if (sh->stopped != NULL || sh->quit || sh->restart)
      return;   // Code run by commands while stopped never stops

   bool matched = false;
   for (unsigned i = 0; !matched && i < sh->nlbreaks; i++) {
      const shell_line_break_t *b = &(sh->lbreaks[i]);
      matched = b->line == loc->first_line && shell_match_file(b->file, loc);
   }

   bool step = false;
   switch (sh->step) {
   case STEP_INTO: step = true; break;
   case STEP_OVER: step = (depth <= sh->step_depth); break;
   case STEP_OUT:  step = (depth < sh->step_depth); break;
   case STEP_NONE: break;
   }

   if (!matched && !step)
      return;

   // Only stop in processes and the subprograms they call
   jit_stack_trace_t *stack = jit_stack_trace();
   rt_proc_t *proc = NULL;
   if (stack->count > 0)
      proc = shell_frame_proc(sh, &(stack->frames[stack->count - 1]));

   shell_line_break_t *hit = NULL;
   if (matched && proc != NULL)
      hit = shell_hit_line(sh, loc, proc, stack);

   if (proc == NULL || (hit == NULL
                        && (!step || (sh->step != STEP_INTO
                                      && proc != sh->step_proc)))) {
      free(stack);
      return;
   }

   Tcl_Obj *command = hit != NULL ? hit->command : sh->step_command;
   if (command != NULL)
      Tcl_IncrRefCount(command);

   if (sh->step_command != NULL) {
      Tcl_DecrRefCount(sh->step_command);
      sh->step_command = NULL;
   }

   shell_stop_t stop = {
      .stack = stack,
      .proc  = proc,
      .id    = hit != NULL ? hit->id : 0,
      .depth = depth,
   };

   shell_stop_process(sh, &stop, command);
}

static bool shell_pause_cb(rt_model_t *m, void *ctx)
{
   tcl_shell_t *sh = ctx;

   if (sh->stopped != NULL || sh->quit || sh->restart)
      return true;   // Code run by commands while stopped never stops

   jit_stack_trace_t *stack = jit_stack_trace();
   rt_proc_t *proc = NULL;
   if (stack->count > 0)
      proc = shell_frame_proc(sh, &(stack->frames[stack->count - 1]));

   if (proc == NULL) {
      free(stack);
      return false;
   }

   // A process that called $stop waits at the prompt like one stopped
   // at a breakpoint
   shell_stop_t stop = {
      .stack   = stack,
      .proc    = proc,
      .depth   = stack->count,
      .systask = true,
   };

   shell_cancel_step(sh);
   shell_stop_process(sh, &stop, NULL);
   return true;
}

static void shell_stop_process(tcl_shell_t *sh, shell_stop_t *stop,
                               Tcl_Obj *command)
{
   jit_stack_trace_t *stack = stop->stack;

   sh->stopped = stop;
   sh->step = STEP_NONE;
   sh->resume = false;

   const bool breakable = relaxed_load(&sh->breakable);
   const bool evaluating = relaxed_load(&sh->evaluating);
   relaxed_store(&sh->evaluating, false);
   relaxed_store(&sh->breakable, false);   // Ctrl-C while stopped

   shell_update_now(sh);

   if (sh->handler.stopped != NULL)
      (*sh->handler.stopped)(sh->handler.context);

   if (command != NULL) {
      // The command typed at the prompt chooses the form of the reply
      const bool json_result = sh->json_result;
      const char *result;
      shell_eval(sh, Tcl_GetString(command), &result);
      Tcl_DecrRefCount(command);
      sh->json_result = json_result;
   }

   if (!sh->resume) {
      // Read commands until one of them resumes the simulation
      LOCAL_TEXT_BUF tb = tb_new();
      shell_stop_reply(sh, tb);
      nvc_printf("$+black$%s$$\n", tb_get(tb));

      char *line;
      while (!sh->resume && !sh->quit && (line = (*sh->getline)(sh))) {
         const char *result = NULL;
         if (shell_eval(sh, line, &result) && *result != '\0')
            nvc_printf("$+black$%s$$\n", result);

         free(line);
      }

      if (!sh->resume) {
         // End of input: finish the current cycle and leave the shell
         sh->quit = true;
         sh->step = STEP_NONE;
         model_stop(sh->model);
      }
   }

   sh->stopped = NULL;
   sh->resume = false;
   free(stack);

   atomic_store(&sh->break_requests, 0);
   relaxed_store(&sh->breakable, breakable);
   relaxed_store(&sh->evaluating, evaluating);
}

static void shell_update_debug_hook(tcl_shell_t *sh)
{
   // All code runs in the interpreter while the hook is installed
   sh->debugging = sh->nlbreaks > 0 || sh->step != STEP_NONE;
   if (sh->debugging)
      jit_set_debug_hook(sh->jit, shell_debug_cb, sh);
   else
      jit_set_debug_hook(sh->jit, NULL, NULL);
}

static void shell_cancel_step(tcl_shell_t *sh)
{
   // The run may end before the step reaches a statement
   if (sh->step_command != NULL) {
      Tcl_DecrRefCount(sh->step_command);
      sh->step_command = NULL;
   }

   sh->step = STEP_NONE;
}

static bool shell_not_stopped(tcl_shell_t *sh)
{
   if (sh->stopped != NULL) {
      tcl_error(sh, "not allowed while the simulation is stopped in a "
                "process, enter $bold$run$$ to resume");
      return false;
   }

   return true;
}

static const char restart_help[] =
   "Restart the simulation from time zero\n"
   "\n"
   "Syntax:\n"
   "  restart [options]\n"
   "\n"
   "Options:\n"
   "  -nobreakpoint\tDelete all breakpoints and conditions.\n"
   "  -noforce\tDo not force again the signals forced with the force\n"
   "\t\tcommand.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "The design is initialised again without leaving the shell. Tcl "
   "procedures and variables are kept, and so are time breakpoints "
   "that have not been reached, source line breakpoints, conditions "
   "given with the when command, and the "
   "values forced with the force command that are still in effect. "
   "Values given for later times are forced again from time zero. "
   "Deposited values are not kept. A waveform dump starts again at "
   "time zero.\n"
   "\n"
   "When a process is stopped at a source line, the current cycle is "
   "first finished without stopping again and the run or step command "
   "that was interrupted gives the reply of the restart. The same "
   "happens in the script of a condition.\n";

static int shell_cmd_restart(ClientData cd, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;
   else if (sh->handler.restart == NULL)
      return tcl_error(sh, "restart command is not supported");

   bool json = false;
   unsigned flags = RESTART_PENDING;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-noforce") == 0)
         flags |= RESTART_NOFORCE;
      else if (strcmp(opt, "-nobreakpoint") == 0)
         flags |= RESTART_NOBREAK;
      else
         return syntax_error(sh, objv);
   }

   if (pos != objc)
      return syntax_error(sh, objv);

   sh->restart = flags;

   if (sh->in_script) {
      // The run ends when the script returns and gives the reply
      return TCL_OK;
   }
   else if (sh->stopped != NULL) {
      // The model cannot be replaced while a process is running: finish
      // the cycle and restart when the interrupted command returns
      sh->json_result = json;
      sh->step = STEP_NONE;
      sh->resume = true;
      model_stop(sh->model);
      return TCL_OK;
   }

   return shell_restart(sh, json);
}

static const char run_help[] =
   "Start or resume the simulation\n"
   "\n"
   "Syntax:\n"
   "  run [options] [<time> <units>]\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "When a process is stopped at a source line, run without a time "
   "resumes the simulation.\n"
   "\n"
   "Ctrl-C (Ctrl-Break on Windows) ends a run before the next time "
   "step and the next run starts from there; a second one before that "
   "ends nvc. While other commands run it raises an error that a script "
   "can catch. The interactive shell ignores it at the prompt.\n"
   "\n"
   "Examples:\n"
   "  run\n"
   "  run 100 ns\n";

static int shell_cmd_run(ClientData cd, Tcl_Interp *interp,
                         int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;
   static bool sim_running = false;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   if (sh->stopped != NULL) {
      // Resume the stopped run which then gives the reply
      if (objc != pos)
         return tcl_error(sh, "the simulation is stopped in a process, "
                          "enter $bold$run$$ without a time to resume");

      sh->json_result = json;
      sh->step = STEP_NONE;
      sh->resume = true;
      return TCL_OK;
   }
   else if (sh->in_script)
      return tcl_error(sh, "not allowed in the script of a condition");
   else if (sim_running)
      return tcl_error(sh, "simulation already running");

   uint64_t stop_time = UINT64_MAX;
   if (objc - pos == 2) {
      uint64_t duration;
      if (!shell_parse_time(sh, objv[pos], objv[pos + 1], &duration))
         return TCL_ERROR;

      stop_time = model_stop_time(sh->model) + duration;
   }
   else if (objc != pos)
      return tcl_error(sh, "usage: $bold$run [time units]$$");

   sh->run_stop = stop_time;
   stop_time = shell_run_limit(sh);

   sh->json_result = json;
   shell_update_debug_hook(sh);

   sim_running = true;
   const bool interrupted = shell_model_run(sh, stop_time);
   sim_running = false;

   stop_time = shell_run_limit(sh);   // May have changed while stopped

   shell_cancel_step(sh);

   return shell_run_result(sh, sh->json_result,
                           model_finished(sh->model),
                           interrupted, stop_time);
}

static const char step_help[] =
   "Advance the simulation by a single cycle or statement\n"
   "\n"
   "Syntax:\n"
   "  step [options]\n"
   "\n"
   "Options:\n"
   "  -delta\tRun one delta cycle or time step. This is the default\n"
   "\t\twhen the simulation is not stopped in a process.\n"
   "  -time\t\tRun to the end of the current time step, or if it has\n"
   "\t\talready finished, the whole of the next time step.\n"
   "  -into\t\tRun until a process starts a new source line, also in\n"
   "\t\ta called subprogram. This is the default when stopped.\n"
   "  -over\t\tRun until the stopped process starts a new source line\n"
   "\t\toutside the subprograms called from the current one.\n"
   "  -out\t\tRun until the stopped process returns from the current\n"
   "\t\tsubprogram.\n"
   "  -command <script>\tEvaluate the script when the step stops.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "The now and deltas variables give the new simulation "
   "time and delta cycle number. The -over and -out options need a "
   "process stopped by a breakpoint or step.\n";

static int shell_cmd_step(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false, whole_time = false, cycle = false;
   shell_step_t mode = STEP_NONE;
   Tcl_Obj *command = NULL;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-time") == 0)
         whole_time = cycle = true;
      else if (strcmp(opt, "-delta") == 0) {
         whole_time = false;
         cycle = true;
      }
      else if (strcmp(opt, "-into") == 0)
         mode = STEP_INTO;
      else if (strcmp(opt, "-over") == 0)
         mode = STEP_OVER;
      else if (strcmp(opt, "-out") == 0)
         mode = STEP_OUT;
      else if (strcmp(opt, "-command") == 0 && pos < objc)
         command = objv[pos++];
      else
         return syntax_error(sh, objv);
   }

   if (pos != objc || (cycle && mode != STEP_NONE))
      return syntax_error(sh, objv);
   else if (sh->in_script)
      return tcl_error(sh, "not allowed in the script of a condition");

   if (sh->stopped != NULL) {
      if (cycle)
         return tcl_error(sh, "the simulation is stopped in a process, "
                          "enter $bold$run$$ to finish the cycle");
      else if (!sh->debugging)
         return tcl_error(sh, "cannot step from a %s in a run started "
                          "without source line breakpoints, enter "
                          "$bold$run$$ to resume", "$stop");

      sh->step = mode == STEP_NONE ? STEP_INTO : mode;
      sh->step_proc = sh->stopped->proc;
      sh->step_depth = sh->stopped->depth;

      // Leaving the process itself is the same as stepping over
      if (sh->step == STEP_OUT && sh->step_depth <= 1)
         sh->step = STEP_OVER;
   }
   else if (mode == STEP_OVER || mode == STEP_OUT)
      return tcl_error(sh, "the simulation is not stopped in a process");
   else if (mode == STEP_INTO) {
      sh->step = STEP_INTO;
      sh->step_proc = NULL;
      sh->step_depth = 0;
   }
   else if (command != NULL)
      return tcl_error(sh, "the $bold$-command$$ option needs a step by "
                       "statement");

   if (sh->step_command != NULL)
      Tcl_DecrRefCount(sh->step_command);

   if ((sh->step_command = command) != NULL)
      Tcl_IncrRefCount(command);

   sh->json_result = json;

   if (sh->stopped != NULL) {
      sh->resume = true;
      return TCL_OK;
   }

   shell_update_debug_hook(sh);

   bool more, interrupted = false;
   uint64_t stop_time = UINT64_MAX;
   if (sh->step == STEP_INTO) {
      // Run until any process starts a statement or a time breakpoint
      sh->run_stop = stop_time;
      stop_time = shell_run_limit(sh);

      interrupted = shell_model_run(sh, stop_time);
      more = !model_finished(sh->model);
      stop_time = shell_run_limit(sh);
   }
   else
      more = model_step_cycle(sh->model, whole_time);

   shell_cancel_step(sh);

   return shell_run_result(sh, sh->json_result, !more, interrupted,
                           stop_time);
}

static const char breakpoint_help[] =
   "Stop the simulation at a given time or source line\n"
   "\n"
   "Syntax:\n"
   "  breakpoint add [options] <time> <units>\n"
   "  breakpoint add [options] <file>:<line>\n"
   "  breakpoint list [options]\n"
   "  breakpoint delete [options] <id>|all\n"
   "\n"
   "Options:\n"
   "  -command <script>\tEvaluate the script when a process stops at\n"
   "\t\t\tthe source line.\n"
   "  -condition <cond>\tOnly count and stop when the condition is true.\n"
   "  -hits <n>\t\tStop from the given number of hits on.\n"
   "  -json\t\t\tReply with a single line JSON object.\n"
   "\n"
   "The time is absolute simulation time and must be after the current "
   "time. The run command stops once all events up to the "
   "breakpoint time have been processed and then deletes the breakpoint.\n"
   "\n"
   "A process stops when it starts to execute the source line. The file "
   "name matches the whole path of a source file or its last components. "
   "A line where no statement starts moves the breakpoint to the next "
   "line with a statement. "
   "The shell then reads commands until run or step resumes the "
   "simulation; the stack and locals commands show where it stopped. "
   "While a source line breakpoint exists all code runs in the "
   "interpreter.\n"
   "\n"
   "A condition is written as for the when command. Names without a "
   "slash are looked up in the subprogram and process that execute the "
   "line and then in the regions around the process.\n"
   "\n"
   "Examples:\n"
   "  breakpoint add 250 ns\n"
   "  breakpoint add counter.vhd:42\n"
   "  breakpoint add -condition {count > 5} -hits 3 counter.vhd:42\n"
   "  breakpoint delete all\n";

typedef struct {
   const char *file;
   unsigned    line;
   unsigned    found;
   bool        known;
   hset_t     *subrs;   // Verilog subroutines that were already searched
} shell_line_search_t;

static void shell_search_loc(const loc_t *loc, bool stmt,
                             shell_line_search_t *search)
{
   if (loc->first_line == LINE_INVALID || !shell_match_file(search->file, loc))
      return;

   search->known = true;

   if (stmt && loc->first_line >= search->line
       && loc->first_line < search->found)
      search->found = loc->first_line;
}

static void shell_search_vlog_cb(vlog_node_t v, void *ctx);

static void shell_search_call_cb(vlog_node_t v, void *ctx)
{
   // The subroutine may be declared in a package or in another instance
   shell_line_search_t *search = ctx;

   switch (vlog_kind(v)) {
   case V_USER_FCALL:
   case V_USER_TCALL:
      if (search->subrs != NULL && vlog_has_ref(v)) {
         vlog_node_t d = vlog_ref(v);
         if (hset_contains(search->subrs, d))
            break;

         hset_insert(search->subrs, d);

         const int nstmts = vlog_stmts(d);
         for (int i = 0; i < nstmts; i++)
            vlog_visit(vlog_stmt(d, i), shell_search_vlog_cb, ctx);
      }
      break;
   default:
      break;
   }
}

static void shell_search_vlog_cb(vlog_node_t v, void *ctx)
{
   shell_search_loc(vlog_loc(v), true, ctx);
   shell_search_call_cb(v, ctx);
}

static void shell_search_tree_cb(tree_t t, void *ctx)
{
   bool stmt = false;
   switch (tree_kind(t)) {
   case T_WAIT:
   case T_VAR_ASSIGN:
   case T_SIGNAL_ASSIGN:
   case T_COND_ASSIGN:
   case T_FORCE:
   case T_RELEASE:
   case T_ASSERT:
   case T_IF:
   case T_CASE:
   case T_MATCH_CASE:
   case T_WHILE:
   case T_FOR:
   case T_EXIT:
   case T_NEXT:
   case T_RETURN:
   case T_NULL:
   case T_PCALL:
   case T_PROT_PCALL:
   case T_SEQUENCE:
      stmt = true;
      break;
   case T_VAR_DECL:
   case T_CONST_DECL:
      stmt = tree_has_value(t);   // Initialised when the scope starts
      break;
   case T_VERILOG:
      switch (vlog_kind(tree_vlog(t))) {
      case V_ALWAYS:
      case V_INITIAL:
      case V_FINAL:
         vlog_visit(tree_vlog(t), shell_search_vlog_cb, ctx);
         break;
      case V_ASSIGN:
         vlog_visit(tree_vlog(t), shell_search_call_cb, ctx);
         break;
      default:
         break;
      }
      break;
   default:
      break;
   }

   shell_search_loc(tree_loc(t), stmt, ctx);
}

static bool shell_find_line(tcl_shell_t *sh, const char *file,
                            unsigned *line)
{
   // Find the first line at or after the given one where a statement
   // starts in a source file of the design
   shell_line_search_t search = {
      .file  = file,
      .line  = *line,
      .found = LINE_INVALID,
      .subrs = hset_new(16),
   };

   tree_visit(sh->top, shell_search_tree_cb, &search);

   rt_scope_t *root = root_scope(sh->model);
   for (int i = 0; i < root->children.count; i++) {
      rt_scope_t *s = root->children.items[i];
      if (s->kind != SCOPE_PACKAGE)
         continue;

      tree_visit(s->where, shell_search_tree_cb, &search);

      tree_t body = body_of(s->where);
      if (body != NULL)
         tree_visit(body, shell_search_tree_cb, &search);
   }

   hset_free(search.subrs);

   if (!search.known) {
      tcl_error(sh, "no source file of the design matches '%s'", file);
      return false;
   }
   else if (search.found == LINE_INVALID) {
      tcl_error(sh, "no statement at or after line %u of %s", *line, file);
      return false;
   }

   *line = search.found;
   return true;
}

static bool shell_parse_line(const char *str, char **file, unsigned *line)
{
   // The line number follows the last colon so the file name may contain
   // a drive letter
   const char *colon = strrchr(str, ':');
   if (colon == NULL || colon == str || colon[1] == '\0')
      return false;

   char *eptr;
   const unsigned long value = strtoul(colon + 1, &eptr, 10);
   if (*eptr != '\0' || value == 0 || value >= LINE_INVALID)
      return false;

   *file = xstrndup(str, colon - str);
   *line = value;
   return true;
}

typedef struct {
   rt_proc_t               *proc;
   const jit_stack_trace_t *stack;   // NULL if not stopped in the process
   unsigned                 line;
} shell_place_t;

typedef struct {
   ident_t  name;
   unsigned line;
   tree_t   found;
} shell_loop_search_t;

static shell_object_t *shell_find_exact(tcl_shell_t *sh, const char *name);
static shell_value_t *shell_get_value(tcl_shell_t *sh, const char *name,
                                      const char **suffix);
static const void *shell_value_data(const shell_value_t *sv);
static bool shell_select(tcl_shell_t *sh, const char *name,
                         const char *suffix, type_t *type, const void **ptr);
static bool shell_cond_value(tcl_shell_t *sh, const char *name,
                             const shell_value_t *sv, type_t type,
                             const void *ptr, cond_object_t *obj);
static bool shell_cond_signal(tcl_shell_t *sh, const char *name,
                              cond_object_t *obj);
static tree_t shell_find_local(tree_t container, ident_t name,
                               const char **kind);
static const void *shell_param_data(tree_t port, const void *ptr);
static const char *shell_simple_name(const char *str, text_buf_t *tb);

static bool shell_cond_path(tcl_shell_t *sh, const char *path,
                            cond_object_t *obj, bool *found)
{
   // Look up the absolute path of an object or an element of one
   const char *suffix;
   *found = shell_find_element(sh, path, &suffix) != NULL;
   if (!*found) {
      tcl_error(sh, "cannot find name '%s'", path);
      return false;
   }

   shell_value_t *sv = shell_get_value(sh, path, &suffix);
   if (sv == NULL)
      return shell_cond_signal(sh, path, obj);

   type_t type = sv->decl != NULL ? tree_type(sv->decl) : NULL;
   const void *ptr = shell_value_data(sv);
   return shell_select(sh, path, suffix, &type, &ptr)
      && shell_cond_value(sh, path, sv, type, ptr, obj);
}

static bool shell_cond_resolve(tcl_shell_t *sh, const char *name,
                               cond_object_t *obj, void *ctx)
{
   char *path LOCAL = xasprintf("%s%s", *name == '/' ? "" : "/", name);

   bool found;
   if (shell_cond_path(sh, path, obj, &found))
      return true;
   else if (!found)
      tcl_error(sh, "cannot find name '%s'", name);

   return false;
}

static void shell_search_loop_cb(tree_t t, void *ctx)
{
   // Innermost loop around the line with this parameter
   shell_loop_search_t *search = ctx;

   if (tree_kind(t) != T_FOR || tree_ident(tree_decl(t, 0)) != search->name)
      return;

   const loc_t *loc = tree_loc(t);
   if (search->line < loc->first_line
       || search->line > loc->first_line + loc->line_delta)
      return;
   else if (search->found == NULL
            || tree_loc(search->found)->first_line <= loc->first_line)
      search->found = t;
}

static bool shell_cond_local(tcl_shell_t *sh, const char *name,
                             const shell_place_t *place, tree_t container,
                             jit_handle_t handle, const void *context,
                             cond_object_t *obj, bool *found)
{
   // Variable of a subprogram or parameter of a loop
   LOCAL_TEXT_BUF base = tb_new();
   const char *suffix = shell_simple_name(name, base);

   *found = false;

   if (tb_len(base) == 0)
      return false;
   else if (*name != '\\')
      tb_upcase(base);

   ident_t id = ident_new(tb_get(base)), var = id;
   shell_loop_search_t search = { .name = id, .line = place->line };
   tree_visit(container, shell_search_loop_cb, &search);

   const char *kind;
   tree_t decl;
   if (search.found != NULL) {
      decl = tree_decl(search.found, 0);
      var = ident_prefix(id, tree_ident(search.found), '.');
   }
   else if ((decl = shell_find_local(container, id, &kind)) == NULL)
      return false;

   ident_t it;
   ptrdiff_t offset;
   for (int nth = 0; context != NULL
           && jit_get_frame_var_info(sh->jit, handle, nth, &it, &offset);
        nth++) {
      if (it != var)
         continue;

      type_t type = tree_type(decl);
      const void *ptr = context + offset;
      if (tree_kind(decl) == T_PARAM_DECL)
         ptr = shell_param_data(decl, ptr);

      *found = true;
      return shell_select(sh, name, suffix, &type, &ptr)
         && shell_cond_value(sh, name, NULL, type, ptr, obj);
   }

   // Variables of a function are kept in registers
   *found = true;
   tcl_error(sh, "the value of '%s' is not known here", name);
   return false;
}

static bool shell_cond_place(tcl_shell_t *sh, const char *name,
                             cond_object_t *obj, void *ctx)
{
   // Names in the condition of a line breakpoint
   const shell_place_t *place = ctx;
   if (*name == '/')
      return shell_cond_resolve(sh, name, obj, NULL);

   rt_proc_t *proc = place->proc;
   bool found;

   if (place->stack != NULL && place->stack->count > 1) {
      const jit_frame_t *frame = &(place->stack->frames[0]);
      if (frame->object != NULL) {
         tree_t container = tree_from_object(frame->object);
         const bool ok = shell_cond_local(sh, name, place, container,
                                          frame->handle, frame->context,
                                          obj, &found);
         if (found)
            return ok;
      }
   }
   else if (tree_kind(proc->where) == T_PROCESS
            && proc->privdata != MPTR_INVALID) {
      const bool ok = shell_cond_local(sh, name, place, proc->where,
                                       proc->closure.handle,
                                       *mptr_get(proc->privdata), obj, &found);
      if (found)
         return ok;
   }

   // Then the process and the regions around it, first for a name that is
   // spelt in the same way
   LOCAL_TEXT_BUF path = tb_new();
   for (int pass = 0; pass < 2; pass++) {
      tb_rewind(path);
      shell_proc_path(sh, proc, path);
      tb_append(path, '/');

      for (;;) {
         const size_t base = tb_len(path);
         tb_cat(path, name);

         if (pass > 0 || shell_find_exact(sh, tb_get(path)) != NULL) {
            const bool ok = shell_cond_path(sh, tb_get(path), obj, &found);
            if (found)
               return ok;
         }

         tb_trim(path, base);

         const char *str = tb_get(path);
         size_t len = base - 1;
         while (len > 0 && str[len - 1] != '/')
            len--;

         if (len == 0)
            break;

         tb_trim(path, len);
      }
   }

   tcl_error(sh, "cannot find name '%s'", name);
   return false;
}

static bool shell_check_line(tcl_shell_t *sh, const char *file, unsigned line,
                             cond_t *cond)
{
   // Check the names in the condition in one process with a statement at
   // this line.  The variables of a subprogram are only known when it runs.
   for (unsigned i = 0; i < sh->nregions; i++) {
      rt_scope_t *scope = sh->regions[i].scope;
      for (int j = 0; j < scope->procs.count; j++) {
         rt_proc_t *proc = scope->procs.items[j];
         shell_line_search_t search = {
            .file  = file,
            .line  = line,
            .found = LINE_INVALID,
         };

         if (tree_kind(proc->where) == T_PROCESS) {
            const int nstmts = tree_stmts(proc->where);
            for (int k = 0; k < nstmts; k++)
               tree_visit(tree_stmt(proc->where, k), shell_search_tree_cb,
                          &search);
         }
         else if (tree_kind(proc->where) == T_VERILOG)
            vlog_visit(tree_vlog(proc->where), shell_search_vlog_cb, &search);

         if (search.found == line) {
            shell_place_t place = { .proc = proc, .line = line };
            return cond_bind(sh, cond, shell_cond_place, &place);
         }
      }
   }

   return true;
}

static shell_line_break_t *shell_hit_line(tcl_shell_t *sh, const loc_t *loc,
                                          rt_proc_t *proc,
                                          const jit_stack_trace_t *stack)
{
   // Count all breakpoints at this line and return the first that stops
   shell_line_break_t *hit = NULL;
   for (unsigned i = 0; i < sh->nlbreaks; i++) {
      shell_line_break_t *b = &(sh->lbreaks[i]);
      if (b->line != loc->first_line || !shell_match_file(b->file, loc))
         continue;

      if (b->cond != NULL) {
         shell_place_t place = {
            .proc  = proc,
            .stack = stack,
            .line  = loc->first_line,
         };

         const bool valid = cond_bind(sh, b->cond, shell_cond_place, &place);
         if (!valid)
            warnf("condition of breakpoint %u: %s", b->id,
                  Tcl_GetStringResult(sh->interp));

         Tcl_ResetResult(sh->interp);

         if (valid && !cond_eval(b->cond, sh->model, true))
            continue;
      }

      b->hits++;

      if (hit == NULL && b->hits >= b->stop_hits)
         hit = b;
   }

   return hit;
}

static void shell_json_condition(text_buf_t *tb, const shell_line_break_t *b)
{
   if (b->text != NULL) {
      json_key(tb, "condition");
      json_string(tb, b->text, strlen(b->text));
   }

   if (b->stop_hits > 0)
      tb_printf(tb, ",\"stop_hits\":%u", b->stop_hits);
}

static void shell_free_when(shell_when_t *w)
{
   if (w->script != NULL)
      Tcl_DecrRefCount(w->script);

   cond_free(w->cond);
   free(w->label);
   free(w->text);
}

static void shell_stop_run(tcl_shell_t *sh, unsigned id, const char *text)
{
   if (sh->when_stop == 0) {
      free(sh->when_text);
      sh->when_text = xstrdup(text);
      sh->when_stop = id;
   }
}

static void shell_run_script(tcl_shell_t *sh, const shell_when_t *w)
{
   // The script may delete the condition
   const unsigned id = w->id;
   char *text LOCAL = xstrdup(w->text);
   Tcl_Obj *script = w->script;
   Tcl_IncrRefCount(script);

   Tcl_InterpState state = Tcl_SaveInterpState(sh->interp, TCL_OK);

   sh->in_script = id;
   sh->script_text = text;
   const int code = Tcl_EvalObjEx(sh->interp, script, TCL_EVAL_GLOBAL);
   sh->in_script = 0;
   sh->script_text = NULL;

   if (code == TCL_ERROR) {
      const char *info =
         Tcl_GetVar(sh->interp, "::errorInfo", TCL_GLOBAL_ONLY);
      errorf("%s", info ?: Tcl_GetStringResult(sh->interp));
      notef("the script of condition %u failed", id);
      shell_stop_run(sh, id, text);
   }

   Tcl_RestoreInterpState(sh->interp, state);
   Tcl_DecrRefCount(script);
}

static bool shell_cycle_cb(rt_model_t *m, void *ctx)
{
   // Runs between two simulation cycles so the commands in a script
   // behave as if entered at the prompt
   tcl_shell_t *sh = ctx;

   if (sh->quit || sh->restart)
      return true;   // Already ending

   bool fired = false;
   for (unsigned i = 0; i < sh->nwhens; i++) {
      shell_when_t *w = &(sh->whens[i]);
      const bool value = cond_eval(w->cond, m, true);
      w->fired = value && !w->last;
      w->last = value && (!cond_has_event(w->cond)
                          || cond_eval(w->cond, m, false));
      fired |= w->fired;
   }

   if (!fired)
      return true;

   shell_update_now(sh);

   // A script may add or delete conditions
   for (unsigned next = 0; next < sh->nwhens && !sh->quit && !sh->restart; ) {
      shell_when_t *w = &(sh->whens[next]);
      if (!w->fired) {
         next++;
         continue;
      }

      w->fired = false;
      w->hits++;

      if (w->script == NULL)
         shell_stop_run(sh, w->id, w->text);
      else {
         shell_run_script(sh, w);
         next = 0;
      }
   }

   return sh->when_stop == 0 && !sh->quit && !sh->restart;
}

static void shell_whens_changed(tcl_shell_t *sh)
{
   // No cost for the simulation if there are no conditions
   if (sh->nwhens > 0)
      model_set_cycle_cb(sh->model, shell_cycle_cb, sh);
   else
      model_set_cycle_cb(sh->model, NULL, NULL);
}

static void shell_delete_when(tcl_shell_t *sh, unsigned pos)
{
   shell_free_when(&(sh->whens[pos]));
   memmove(sh->whens + pos, sh->whens + pos + 1,
           (sh->nwhens - pos - 1) * sizeof(shell_when_t));
   sh->nwhens--;

   shell_whens_changed(sh);
}

static unsigned shell_delete_whens(tcl_shell_t *sh)
{
   const unsigned count = sh->nwhens;
   while (sh->nwhens > 0)
      shell_delete_when(sh, sh->nwhens - 1);

   return count;
}

static void shell_bind_whens(tcl_shell_t *sh)
{
   // Find the objects in the new model after a restart
   for (unsigned i = 0; i < sh->nwhens; ) {
      shell_when_t *w = &(sh->whens[i]);
      if (cond_bind(sh, w->cond, shell_cond_resolve, NULL)) {
         w->last = cond_eval(w->cond, sh->model, false);
         w->hits = 0;
         i++;
      }
      else {
         warnf("condition %u deleted: %s", w->id,
               Tcl_GetStringResult(sh->interp));
         shell_delete_when(sh, i);
      }
   }

   sh->when_stop = 0;
   shell_whens_changed(sh);
}

static void shell_json_whens(tcl_shell_t *sh, text_buf_t *tb)
{
   json_key(tb, "whens");
   tb_append(tb, '[');

   for (unsigned i = 0; i < sh->nwhens; i++) {
      const shell_when_t *w = &(sh->whens[i]);
      if (i > 0)
         tb_append(tb, ',');
      tb_printf(tb, "{\"id\":%u", w->id);
      if (w->label != NULL) {
         json_key(tb, "label");
         json_string(tb, w->label, strlen(w->label));
      }
      json_key(tb, "condition");
      json_string(tb, w->text, strlen(w->text));
      if (w->script != NULL) {
         Tcl_Size len;
         const char *str = Tcl_GetStringFromObj(w->script, &len);
         json_key(tb, "script");
         json_string(tb, str, len);
      }
      tb_printf(tb, ",\"hits\":%u}", w->hits);
   }

   tb_append(tb, ']');
}

static void shell_list_whens(tcl_shell_t *sh, Tcl_Obj *list)
{
   for (unsigned i = 0; i < sh->nwhens; i++) {
      const shell_when_t *w = &(sh->whens[i]);
      Tcl_Obj *d = Tcl_NewDictObj();
      tcl_dict_put(sh, d, "id", Tcl_NewIntObj(w->id));
      if (w->label != NULL)
         tcl_dict_put(sh, d, "label", Tcl_NewStringObj(w->label, -1));
      tcl_dict_put(sh, d, "condition", Tcl_NewStringObj(w->text, -1));
      if (w->script != NULL)
         tcl_dict_put(sh, d, "script", w->script);
      tcl_dict_put(sh, d, "hits", Tcl_NewIntObj(w->hits));
      Tcl_ListObjAppendElement(sh->interp, list, d);
   }
}

static const char when_help[] =
   "Run a script when a condition becomes true\n"
   "\n"
   "Syntax:\n"
   "  when [options] <condition> [<script>]\n"
   "  when [-json]\n"
   "\n"
   "Options:\n"
   "  -label <name>\tName for the nowhen command.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "Without a script the condition ends the run like a breakpoint and "
   "without arguments the command lists all conditions.\n"
   "\n"
   "A condition compares objects named as for the examine command with "
   "values as printed by that command, or with other objects. The "
   "operators are == = != /= < <= > >= and the comparisons can be "
   "joined with and, or, not and parentheses. The name of an object "
   "alone is true if it is not zero or false, and <signal>'event is "
   "true in the delta cycle where the signal changes. A decimal number "
   "is compared with the numeric value of a vector.\n"
   "\n"
   "Conditions are checked at the end of each delta cycle. The script "
   "runs before the next one and only when the condition was not true "
   "already. It may use the commands stop, force, examine and others but "
   "not run or step.\n"
   "\n"
   "Examples:\n"
   "  when {/uut/state == ERROR and /uut/count > 5}\n"
   "  when -label w {/uut/en'event and /uut/en = '1'} {puts \"$now\"}\n"
   "  nowhen w\n";

static bool shell_check_label(tcl_shell_t *sh, const char *label)
{
   if (*label == '\0' || strcmp(label, "all") == 0
       || strspn(label, "0123456789") == strlen(label)) {
      tcl_error(sh, "invalid label '%s'", label);
      return false;
   }

   for (unsigned i = 0; i < sh->nwhens; i++) {
      const char *other = sh->whens[i].label;
      if (other != NULL && strcmp(other, label) == 0) {
         tcl_error(sh, "label '%s' is already used by condition %u", label,
                   sh->whens[i].id);
         return false;
      }
   }

   return true;
}

static int shell_cmd_when(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   const char *label = NULL;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-label") == 0 && pos < objc)
         label = Tcl_GetString(objv[pos++]);
      else
         return syntax_error(sh, objv);
   }

   if (pos == objc && label == NULL) {
      if (json) {
         LOCAL_TEXT_BUF tb = tb_new();
         json_begin(tb);
         shell_json_whens(sh, tb);
         return json_reply(sh, tb);
      }

      Tcl_Obj *list = Tcl_NewListObj(0, NULL);
      shell_list_whens(sh, list);
      Tcl_SetObjResult(interp, list);
      return TCL_OK;
   }
   else if (pos == objc || objc - pos > 2)
      return syntax_error(sh, objv);
   else if (label != NULL && !shell_check_label(sh, label))
      return TCL_ERROR;

   const char *text = Tcl_GetString(objv[pos]);
   cond_t *cond = cond_parse(sh, text);
   if (cond == NULL)
      return TCL_ERROR;
   else if (!cond_bind(sh, cond, shell_cond_resolve, NULL)) {
      cond_free(cond);
      return TCL_ERROR;
   }

   if (sh->nwhens == sh->whenalloc) {
      sh->whenalloc = MAX(sh->whenalloc * 2, 8);
      sh->whens = xrealloc_array(sh->whens, sh->whenalloc,
                                 sizeof(shell_when_t));
   }

   shell_when_t *w = &(sh->whens[sh->nwhens++]);
   *w = (shell_when_t){
      .id     = ++(sh->nextbreak),
      .label  = label != NULL ? xstrdup(label) : NULL,
      .text   = xstrdup(text),
      .cond   = cond,
      .script = pos + 1 < objc ? objv[pos + 1] : NULL,
      .last   = cond_eval(cond, sh->model, false),
   };

   if (w->script != NULL)
      Tcl_IncrRefCount(w->script);

   shell_whens_changed(sh);

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      tb_printf(tb, ",\"id\":%u", w->id);
      if (label != NULL) {
         json_key(tb, "label");
         json_string(tb, label, strlen(label));
      }
      json_key(tb, "condition");
      json_string(tb, text, strlen(text));
      tb_printf(tb, ",\"true\":%s", w->last ? "true" : "false");
      return json_reply(sh, tb);
   }
   else if (w->last)
      notef("condition %u is true now, it takes effect when it becomes true "
            "again", w->id);

   Tcl_SetObjResult(interp, Tcl_NewIntObj(w->id));
   return TCL_OK;
}

static const char nowhen_help[] =
   "Delete a condition made with the when command\n"
   "\n"
   "Syntax:\n"
   "  nowhen [options] <id>|<label>|all\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "Examples:\n"
   "  nowhen 3\n"
   "  nowhen all\n";

static int shell_cmd_nowhen(ClientData cd, Tcl_Interp *interp,
                            int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   if (pos + 1 != objc)
      return syntax_error(sh, objv);

   unsigned deleted = 0;
   const char *arg = Tcl_GetString(objv[pos]);
   if (strcmp(arg, "all") == 0)
      deleted = shell_delete_whens(sh);
   else {
      int id = 0;
      if (Tcl_GetIntFromObj(NULL, objv[pos], &id) != TCL_OK)
         id = 0;

      for (unsigned i = 0; i < sh->nwhens; i++) {
         const shell_when_t *w = &(sh->whens[i]);
         if ((int)w->id == id
             || (w->label != NULL && strcmp(w->label, arg) == 0)) {
            shell_delete_when(sh, i);
            deleted++;
            break;
         }
      }

      if (deleted == 0)
         return tcl_error(sh, "no condition '%s'", arg);
   }

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      tb_printf(tb, ",\"deleted\":%u", deleted);
      return json_reply(sh, tb);
   }

   return TCL_OK;
}

static const char stop_help[] =
   "End the run from the script of a condition\n"
   "\n"
   "Syntax:\n"
   "  stop\n"
   "\n"
   "The run ends when the script returns. The next run command goes on "
   "from there. In the script of a source line breakpoint, where the "
   "process is stopped already, the command has no effect.\n"
   "\n"
   "Examples:\n"
   "  when {/uut/count > 5} {puts [examine /uut/state]; stop}\n";

static int shell_cmd_stop(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (objc != 1)
      return syntax_error(sh, objv);
   else if (sh->stopped != NULL)
      return TCL_OK;
   else if (!sh->in_script)
      return tcl_error(sh, "only allowed in the script of a condition");

   shell_stop_run(sh, sh->in_script, sh->script_text);
   return TCL_OK;
}

static int shell_cmd_breakpoint(ClientData cd, Tcl_Interp *interp,
                                int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;
   else if (objc < 2)
      return syntax_error(sh, objv);

   const char *cmd = Tcl_GetString(objv[1]);

   bool json = false;
   Tcl_Obj *command = NULL;
   const char *condition = NULL;
   int pos = 2, stop_hits = 0;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-command") == 0 && pos < objc
               && strcmp(cmd, "add") == 0)
         command = objv[pos++];
      else if (strcmp(opt, "-condition") == 0 && pos < objc
               && strcmp(cmd, "add") == 0)
         condition = Tcl_GetString(objv[pos++]);
      else if (strcmp(opt, "-hits") == 0 && pos < objc
               && strcmp(cmd, "add") == 0) {
         if (Tcl_GetIntFromObj(NULL, objv[pos], &stop_hits) != TCL_OK
             || stop_hits <= 0)
            return tcl_error(sh, "invalid number of hits '%s'",
                             Tcl_GetString(objv[pos]));
         pos++;
      }
      else
         return syntax_error(sh, objv);
   }

   LOCAL_TEXT_BUF tb = tb_new();
   if (json)
      json_begin(tb);

   if (strcmp(cmd, "add") == 0 && objc - pos == 1) {
      char *file;
      unsigned line;
      if (!shell_parse_line(Tcl_GetString(objv[pos]), &file, &line))
         return tcl_error(sh, "invalid source location '%s', expected "
                          "<file>:<line>", Tcl_GetString(objv[pos]));

      // A line without a statement moves to the next one with a statement
      const unsigned requested = line;
      if (!shell_find_line(sh, file, &line)) {
         free(file);
         return TCL_ERROR;
      }

      cond_t *cond = NULL;
      if (condition != NULL) {
         if ((cond = cond_parse(sh, condition)) == NULL
             || !shell_check_line(sh, file, line, cond)) {
            cond_free(cond);
            free(file);
            return TCL_ERROR;
         }
      }

      if (sh->nlbreaks == sh->lbreakalloc) {
         sh->lbreakalloc = MAX(sh->lbreakalloc * 2, 8);
         sh->lbreaks = xrealloc_array(sh->lbreaks, sh->lbreakalloc,
                                      sizeof(shell_line_break_t));
      }

      if (command != NULL)
         Tcl_IncrRefCount(command);

      const unsigned id = ++(sh->nextbreak);
      sh->lbreaks[sh->nlbreaks++] = (shell_line_break_t){
         .id        = id,
         .file      = file,
         .line      = line,
         .command   = command,
         .cond      = cond,
         .text      = condition != NULL ? xstrdup(condition) : NULL,
         .stop_hits = stop_hits,
      };

      if (sh->in_script)
         shell_update_debug_hook(sh);

      if (sh->stopped != NULL && !sh->debugging)
         notef("breakpoint %u takes effect from the next run: this run "
               "was started without source line breakpoints", id);

      if (json) {
         tb_printf(tb, ",\"id\":%u,\"file\":", id);
         json_string(tb, file, strlen(file));
         tb_printf(tb, ",\"line\":%u", line);
         if (line != requested)
            tb_printf(tb, ",\"requested\":%u", requested);
         shell_json_condition(tb, &(sh->lbreaks[sh->nlbreaks - 1]));
         return json_reply(sh, tb);
      }
      else if (line != requested)
         notef("breakpoint %u is at line %u of %s, the first statement "
               "after line %u", id, line, file, requested);

      Tcl_SetObjResult(interp, Tcl_NewIntObj(id));
      return TCL_OK;
   }
   else if (strcmp(cmd, "add") == 0) {
      uint64_t when;
      if (objc - pos != 2)
         return syntax_error(sh, objv);
      else if (command != NULL || condition != NULL || stop_hits > 0)
         return tcl_error(sh, "the $bold$%s$$ option needs a source line "
                          "breakpoint", command != NULL ? "-command"
                          : condition != NULL ? "-condition" : "-hits");
      else if (!shell_parse_time(sh, objv[pos], objv[pos + 1], &when))
         return TCL_ERROR;
      else if (when <= model_now(sh->model, NULL))
         return tcl_error(sh, "breakpoint time must be after the current "
                          "simulation time");

      if (sh->nbreaks == sh->breakalloc) {
         sh->breakalloc = MAX(sh->breakalloc * 2, 8);
         sh->breaks = xrealloc_array(sh->breaks, sh->breakalloc,
                                     sizeof(shell_break_t));
      }

      const unsigned id = ++(sh->nextbreak);
      sh->breaks[sh->nbreaks++] = (shell_break_t){ id, when };
      shell_breaks_changed(sh);

      if (json) {
         tb_printf(tb, ",\"id\":%u,\"time\":%"PRIu64, id, when);
         return json_reply(sh, tb);
      }

      Tcl_SetObjResult(interp, Tcl_NewIntObj(id));
      return TCL_OK;
   }
   else if (strcmp(cmd, "list") == 0) {
      if (pos != objc)
         return syntax_error(sh, objv);

      // Keep the list ordered by time then creation order
      for (unsigned i = 1; i < sh->nbreaks; i++) {
         shell_break_t b = sh->breaks[i];
         unsigned j = i;
         for (; j > 0 && (sh->breaks[j - 1].when > b.when
                          || (sh->breaks[j - 1].when == b.when
                              && sh->breaks[j - 1].id > b.id)); j--)
            sh->breaks[j] = sh->breaks[j - 1];
         sh->breaks[j] = b;
      }

      Tcl_Obj *list = Tcl_NewListObj(0, NULL);

      if (json) {
         json_key(tb, "breakpoints");
         tb_append(tb, '[');
      }

      for (unsigned i = 0; i < sh->nbreaks; i++) {
         const shell_break_t *b = &(sh->breaks[i]);
         if (json) {
            if (i > 0)
               tb_append(tb, ',');
            tb_printf(tb, "{\"id\":%u,\"time\":%"PRIu64"}", b->id, b->when);
         }
         else {
            Tcl_Obj *d = Tcl_NewDictObj();
            tcl_dict_put(sh, d, "id", Tcl_NewIntObj(b->id));
            tcl_dict_put(sh, d, "time", Tcl_NewWideIntObj(b->when));
            Tcl_ListObjAppendElement(interp, list, d);
         }
      }

      // Source line breakpoints follow in creation order
      for (unsigned i = 0; i < sh->nlbreaks; i++) {
         const shell_line_break_t *b = &(sh->lbreaks[i]);
         if (json) {
            if (i > 0 || sh->nbreaks > 0)
               tb_append(tb, ',');
            tb_printf(tb, "{\"id\":%u,\"file\":", b->id);
            json_string(tb, b->file, strlen(b->file));
            tb_printf(tb, ",\"line\":%u,\"hits\":%u", b->line, b->hits);
            shell_json_condition(tb, b);
            tb_append(tb, '}');
         }
         else {
            Tcl_Obj *d = Tcl_NewDictObj();
            tcl_dict_put(sh, d, "id", Tcl_NewIntObj(b->id));
            tcl_dict_put(sh, d, "file", Tcl_NewStringObj(b->file, -1));
            tcl_dict_put(sh, d, "line", Tcl_NewIntObj(b->line));
            tcl_dict_put(sh, d, "hits", Tcl_NewIntObj(b->hits));
            if (b->text != NULL)
               tcl_dict_put(sh, d, "condition", Tcl_NewStringObj(b->text, -1));
            if (b->stop_hits > 0)
               tcl_dict_put(sh, d, "stop_hits", Tcl_NewIntObj(b->stop_hits));
            Tcl_ListObjAppendElement(interp, list, d);
         }
      }

      if (json) {
         Tcl_DecrRefCount(list);
         tb_append(tb, ']');
         if (sh->nwhens > 0)
            shell_json_whens(sh, tb);
         return json_reply(sh, tb);
      }

      shell_list_whens(sh, list);

      Tcl_SetObjResult(interp, list);
      return TCL_OK;
   }
   else if (strcmp(cmd, "delete") == 0) {
      if (objc - pos != 1)
         return syntax_error(sh, objv);

      unsigned deleted = 0;
      const char *arg = Tcl_GetString(objv[pos]);
      if (strcmp(arg, "all") == 0) {
         deleted = sh->nbreaks + sh->nlbreaks + shell_delete_whens(sh);
         sh->nbreaks = 0;

         while (sh->nlbreaks > 0)
            shell_free_line_break(&(sh->lbreaks[--sh->nlbreaks]));
      }
      else {
         int id;
         if (Tcl_GetIntFromObj(interp, objv[pos], &id) != TCL_OK)
            return tcl_error(sh, "invalid breakpoint '%s'", arg);

         for (unsigned i = 0; i < sh->nbreaks; i++) {
            if ((int)sh->breaks[i].id == id) {
               memmove(sh->breaks + i, sh->breaks + i + 1,
                       (sh->nbreaks - i - 1) * sizeof(shell_break_t));
               sh->nbreaks--;
               deleted++;
               break;
            }
         }

         for (unsigned i = 0; deleted == 0 && i < sh->nlbreaks; i++) {
            if ((int)sh->lbreaks[i].id == id) {
               shell_free_line_break(&(sh->lbreaks[i]));
               memmove(sh->lbreaks + i, sh->lbreaks + i + 1,
                       (sh->nlbreaks - i - 1) * sizeof(shell_line_break_t));
               sh->nlbreaks--;
               deleted++;
            }
         }

         for (unsigned i = 0; deleted == 0 && i < sh->nwhens; i++) {
            if ((int)sh->whens[i].id == id) {
               shell_delete_when(sh, i);
               deleted++;
            }
         }

         if (deleted == 0)
            return tcl_error(sh, "no breakpoint with id %d", id);
      }

      shell_breaks_changed(sh);

      if (json) {
         tb_printf(tb, ",\"deleted\":%u", deleted);
         return json_reply(sh, tb);
      }

      return TCL_OK;
   }
   else
      return syntax_error(sh, objv);
}

static const char stack_help[] =
   "Show the call stack of the stopped process\n"
   "\n"
   "Syntax:\n"
   "  stack [options]\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "Each frame has a level, starting at zero for the innermost frame, a "
   "kind (process, function, procedure or other), a name, the internal "
   "symbol, and the file and line it executes. Only available while a "
   "process is stopped at a breakpoint or after a step.\n"
   "\n"
   "Examples:\n"
   "  stack\n"
   "  stack -json\n";

static int shell_cmd_stack(ClientData cd, Tcl_Interp *interp,
                           int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   bool json = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   if (pos != objc)
      return syntax_error(sh, objv);
   else if (sh->stopped == NULL)
      return tcl_error(sh, "the simulation is not stopped in a process");

   const jit_stack_trace_t *stack = sh->stopped->stack;

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_key(tb, "frames");
      tb_append(tb, '[');
      for (int i = 0; i < stack->count; i++) {
         if (i > 0)
            tb_append(tb, ',');
         shell_frame_json(sh, tb, i);
      }
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   Tcl_Obj *list = Tcl_NewListObj(0, NULL);

   for (int i = 0; i < stack->count; i++) {
      const jit_frame_t *frame = &(stack->frames[i]);

      LOCAL_TEXT_BUF name = tb_new();
      const char *kind = shell_frame_kind(sh, i, name);
      const char *file = loc_file_str(&(frame->loc));

      Tcl_Obj *d = Tcl_NewDictObj();
      tcl_dict_put(sh, d, "level", Tcl_NewIntObj(i));
      tcl_dict_put(sh, d, "kind", Tcl_NewStringObj(kind, -1));
      tcl_dict_put(sh, d, "name", Tcl_NewStringObj(tb_get(name), -1));
      tcl_dict_put(sh, d, "symbol", tcl_ident_string(frame->symbol));
      if (file != NULL)
         tcl_dict_put(sh, d, "file", Tcl_NewStringObj(file, -1));
      if (frame->loc.first_line != LINE_INVALID)
         tcl_dict_put(sh, d, "line", Tcl_NewIntObj(frame->loc.first_line));
      Tcl_ListObjAppendElement(interp, list, d);
   }

   Tcl_SetObjResult(interp, list);
   return TCL_OK;
}

static const char locals_help[] =
   "Show the variables of a frame of the stopped process\n"
   "\n"
   "Syntax:\n"
   "  locals [options]\n"
   "\n"
   "Options:\n"
   "  -frame <level>\tFrame as numbered by the stack command, the\n"
   "\t\tinnermost frame by default.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "Gives the name, kind, type and value of the variables declared in "
   "a process, and of the variables and parameters a procedure keeps "
   "between calls. The value is empty for types the shell cannot "
   "display. Only available while a process is stopped at a breakpoint "
   "or after a step.\n"
   "\n"
   "Examples:\n"
   "  locals\n"
   "  locals -frame 1 -json\n";

static tree_t shell_find_local(tree_t container, ident_t name,
                               const char **kind)
{
   switch (tree_kind(container)) {
   case T_PROCESS:
   case T_FUNC_BODY:
   case T_PROC_BODY:
      break;
   default:
      return NULL;
   }

   const int ndecls = tree_decls(container);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(container, i);
      if (tree_kind(d) == T_VAR_DECL && tree_ident(d) == name) {
         *kind = "variable";
         return d;
      }
      else if (tree_kind(d) == T_CONST_DECL && tree_ident(d) == name) {
         *kind = "constant";
         return d;
      }
   }

   if (tree_kind(container) != T_PROCESS) {
      const int nports = tree_ports(container);
      for (int i = 0; i < nports; i++) {
         tree_t p = tree_port(container, i);
         if (tree_ident(p) == name) {
            *kind = "parameter";
            return p;
         }
      }
   }

   return NULL;
}

static const void *shell_param_data(tree_t port, const void *ptr)
{
   // Parameters are stored as they are passed
   switch (tree_class(port)) {
   case C_SIGNAL:
   case C_FILE:
      return NULL;
   default:
      break;
   }

   type_t type = tree_type(port);
   if (type_is_array(type))
      return type_const_bounds(type) ? *(void *const *)ptr : ptr;
   else if (type_is_record(type))
      return *(void *const *)ptr;
   else if (tree_subkind(port) == PORT_OUT || tree_subkind(port) == PORT_INOUT)
      return *(void *const *)ptr;
   else
      return ptr;
}

static bool shell_has_layout(type_t type)
{
   // Types layout_of() accepts: no access, file or protected types
   if (type_is_integer(type) || type_is_real(type) || type_is_enum(type)
       || type_is_physical(type))
      return true;
   else if (type_is_array(type))
      return shell_has_layout(type_elem(type));
   else if (type_is_record(type)) {
      const int nfields = type_fields(type);
      for (int i = 0; i < nfields; i++) {
         if (!shell_has_layout(tree_type(type_field(type, i))))
            return false;
      }
      return true;
   }
   else
      return false;
}

typedef struct {
   print_flags_t flags;
   size_t        limit;   // Characters before a value is cut or zero
   int64_t       elems;   // Elements shown one by one or zero for all
} shell_format_t;

static bool shell_cut_value(const shell_format_t *fmt, text_buf_t *tb)
{
   if (fmt->limit == 0 || tb_len(tb) < fmt->limit)
      return false;

   tb_cat(tb, "...");
   return true;
}

static bool shell_format_value(tcl_shell_t *sh, type_t type, const void *ptr,
                               const shell_format_t *fmt, text_buf_t *tb);

static bool shell_format_array(tcl_shell_t *sh, type_t type, const void *data,
                               int64_t length, const shell_format_t *fmt,
                               text_buf_t *tb)
{
   type_t elem = type_elem(type);
   const jit_layout_t *el = layout_of(elem);

   print_func_t *fn = printer_for(sh->printer, type);
   if (fn != NULL) {
      int64_t count = length;
      if (fmt->limit > 0)
         count = MIN(count, fmt->limit);

      tb_cat(tb, print_raw(fn, data, count * el->size, fmt->flags));
      if (count < length)
         tb_cat(tb, "...");
      return true;
   }

   // Element by element when the printer does not know the array type
   tb_append(tb, '(');
   for (int64_t i = 0; i < length; i++) {
      if (i > 0)
         tb_cat(tb, ", ");
      if (fmt->elems > 0 && i == fmt->elems) {
         tb_cat(tb, "...");
         break;
      }
      else if (shell_cut_value(fmt, tb))
         return true;

      const void *eptr = (const char *)data + i * el->size;
      if (!shell_format_value(sh, elem, eptr, fmt, tb))
         return false;
   }
   tb_append(tb, ')');
   return true;
}

static bool shell_array_data(type_t type, const void *ptr, const void **data,
                             const ffi_dim_t **dims, int64_t *length)
{
   // Location of the elements of an array variable, the bounds are only
   // stored with the variable if they are not part of the type
   if (dimension_of(type) != 1)
      return false;

   const jit_layout_t *l = layout_of(type);
   if (l->nparts == 1 && l->parts[0].class == LC_DATA) {
      const int size = layout_of(type_elem(type))->size;
      *data = ptr;
      *dims = NULL;
      *length = size > 0 ? l->size / size : 0;
      return true;
   }
   else if (l->nparts == 2 && l->parts[1].class == LC_BOUNDS) {
      *data = *(void *const *)ptr;
      *dims = ptr + l->parts[1].offset;
      *length = ffi_array_length((*dims)[0].length);
      return *data != NULL || *length == 0;
   }
   else
      return false;
}

static bool shell_format_value(tcl_shell_t *sh, type_t type, const void *ptr,
                               const shell_format_t *fmt, text_buf_t *tb)
{
   if (!shell_has_layout(type))
      return false;

   const jit_layout_t *l = layout_of(type);

   if (type_is_record(type)) {
      tb_append(tb, '(');
      const int nfields = type_fields(type);
      for (int i = 0; i < nfields; i++) {
         tree_t f = type_field(type, i);
         if (i > 0)
            tb_cat(tb, ", ");
         if (shell_cut_value(fmt, tb))
            return true;
         tb_istr(tb, ident_downcase(tree_ident(f)));
         tb_cat(tb, " => ");
         const void *fptr = (const char *)ptr + l->parts[i].offset;
         if (!shell_format_value(sh, tree_type(f), fptr, fmt, tb))
            return false;
      }
      tb_append(tb, ')');
      return true;
   }
   else if (type_is_array(type)) {
      const void *data;
      const ffi_dim_t *dims;
      int64_t length;
      if (!shell_array_data(type, ptr, &data, &dims, &length))
         return false;

      return shell_format_array(sh, type, data, length, fmt, tb);
   }

   print_func_t *fn = printer_for(sh->printer, type);
   if (fn == NULL)
      return false;

   tb_cat(tb, print_raw(fn, ptr, l->size, fmt->flags));
   return true;
}

static int shell_cmd_locals(ClientData cd, Tcl_Interp *interp,
                            int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   bool json = false;
   int level = 0, pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-frame") == 0 && pos < objc) {
         if (Tcl_GetIntFromObj(interp, objv[pos++], &level) != TCL_OK)
            return TCL_ERROR;
      }
      else
         return syntax_error(sh, objv);
   }

   if (pos != objc)
      return syntax_error(sh, objv);
   else if (sh->stopped == NULL)
      return tcl_error(sh, "the simulation is not stopped in a process");
   else if (level < 0 || level >= sh->stopped->stack->count)
      return tcl_error(sh, "no frame %d, enter $bold$stack$$ for the "
                       "list of frames", level);

   const jit_frame_t *frame = &(sh->stopped->stack->frames[level]);
   tree_t container = NULL;
   if (frame->object != NULL)
      container = tree_from_object(frame->object);

   LOCAL_TEXT_BUF tb = tb_new();
   LOCAL_TEXT_BUF value = tb_new();
   Tcl_Obj *list = Tcl_NewListObj(0, NULL);

   if (json) {
      json_begin(tb);
      tb_printf(tb, ",\"frame\":%d", level);
      json_key(tb, "variables");
      tb_append(tb, '[');
   }

   const shell_format_t format = { .elems = 256 };

   // Only variables stored in the frame's context have a known address
   const unsigned char *context = frame->context;
   ident_t name;
   ptrdiff_t offset;
   for (int nth = 0, count = 0; context != NULL && container != NULL
           && jit_get_frame_var_info(sh->jit, frame->handle, nth,
                                     &name, &offset); nth++) {
      const char *kind = NULL;
      tree_t decl;
      if (name == NULL || !(decl = shell_find_local(container, name, &kind)))
         continue;

      type_t type = tree_type(decl);
      const void *data = context + offset;
      if (tree_kind(decl) == T_PARAM_DECL)
         data = shell_param_data(decl, data);

      tb_rewind(value);
      const bool valid =
         data != NULL && shell_format_value(sh, type, data, &format, value);

      ident_t lname = ident_downcase(name);

      if (json) {
         if (count++ > 0)
            tb_append(tb, ',');
         tb_cat(tb, "{\"name\":");
         json_string(tb, istr(lname), ident_len(lname));
         tb_printf(tb, ",\"kind\":\"%s\",\"type\":", kind);
         const char *tstr = type_pp(type);
         json_string(tb, tstr, strlen(tstr));
         tb_cat(tb, ",\"value\":");
         if (valid)
            json_string(tb, tb_get(value), tb_len(value));
         else
            tb_cat(tb, "null");
         tb_append(tb, '}');
      }
      else {
         Tcl_Obj *d = Tcl_NewDictObj();
         tcl_dict_put(sh, d, "name", tcl_ident_string(lname));
         tcl_dict_put(sh, d, "kind", Tcl_NewStringObj(kind, -1));
         tcl_dict_put(sh, d, "type", Tcl_NewStringObj(type_pp(type), -1));
         tcl_dict_put(sh, d, "value",
                      Tcl_NewStringObj(valid ? tb_get(value) : "", -1));
         Tcl_ListObjAppendElement(interp, list, d);
      }
   }

   if (json) {
      Tcl_DecrRefCount(list);
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(interp, list);
   return TCL_OK;
}

static const char find_help[] =
   "Find signals and other objects in the design\n"
   "\n"
   "Syntax:\n"
   "  find signals [options] <pattern>\n"
   "  find regions [options] <pattern>\n"
   "  find objects [options] <region or pattern>\n"
   "\n"
   "Options:\n"
   "  -r, -recursive\tInclude subregions in wildcard search.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "Options for objects:\n"
   "  -kind <list>\tOnly these kinds, separated by commas: signal, port, "
   "generic, constant, parameter, localparam, variable.\n"
   "  -value\t\tAdd the present values.\n"
   "  -radix <type>\tFormat of the values as for examine.\n"
   "  -limit <n>\tCut values after this number of characters, 0 for no "
   "limit.  The default is 1024.\n"
   "\n"
   "Objects are signals, generics, constants, parameters and variables, "
   "including those of the processes.  The name of a region stands for "
   "everything declared in it.\n"
   "\n"
   "Examples:\n"
   "  find signals -r /*\tList all signals in the design\n"
   "  find signals /uut/x*\tAll signals in instance UUT that start with X\n"
   "  find regions -r *\tList all regions in the design\n"
   "  find objects -value /uut\tNames and values of all objects of UUT\n";

static int shell_find_objects(tcl_shell_t *sh, int objc,
                              Tcl_Obj *const objv[]);
static char *shell_element_path(tcl_shell_t *sh, const char *name);

static int shell_cmd_find(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;
   char *elem LOCAL = NULL;

   enum { SIGNALS, REGIONS } what;
   if (!shell_has_model(sh))
      return TCL_ERROR;
   else if (objc < 3)
      goto usage;
   else if (strcmp(Tcl_GetString(objv[1]), "signals") == 0)
      what = SIGNALS;
   else if (strcmp(Tcl_GetString(objv[1]), "regions") == 0)
      what = REGIONS;
   else if (strcmp(Tcl_GetString(objv[1]), "objects") == 0)
      return shell_find_objects(sh, objc, objv);
   else
      goto usage;

   bool json = false;
   int pos = 2;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-recursive") == 0 || strcmp(opt, "-r") == 0) {
         // Always recursive for now...
      }
      else if (strcmp(opt, "-json") == 0)
         json = true;
      else
         goto usage;
   }

   if (pos >= objc)
      goto usage;

   const char *glob = Tcl_GetString(objv[pos]);
   if ((elem = shell_element_path(sh, glob)) != NULL)
      glob = elem;

   Tcl_Obj *result = Tcl_NewListObj(0, NULL);
   int found = 0;

 again:
   switch (what) {
   case SIGNALS:
      {
         for (int i = 0; i < sh->nsignals; i++) {
            if (!ident_glob(sh->signals[i].obj.path, glob, -1))
               continue;

            Tcl_Obj *obj = tcl_ident_string(sh->signals[i].obj.path);
            Tcl_ListObjAppendElement(interp, result, obj);
            found++;
         }
      }
      break;

   case REGIONS:
      {
         for (int i = 0; i < sh->nregions; i++) {
            if (!ident_glob(sh->regions[i].obj.path, glob, -1))
               continue;
            else if (i == 0 && glob[0] == '/' && glob[1] != '\0')
               continue;   // The top level is not below itself

            Tcl_Obj *obj = tcl_ident_string(sh->regions[i].obj.path);
            Tcl_ListObjAppendElement(interp, result, obj);
            found++;
         }
         break;
      }
      break;
   }

   if (found == 0 && (glob = shell_below_top(sh, glob)) != NULL)
      goto again;

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_key(tb, "kind");
      tb_cat(tb, what == SIGNALS ? "\"signals\"" : "\"regions\"");
      json_key(tb, "names");
      tb_append(tb, '[');

      Tcl_Size count;
      Tcl_Obj **elems;
      Tcl_ListObjGetElements(interp, result, &count, &elems);
      for (int i = 0; i < count; i++) {
         if (i > 0)
            tb_append(tb, ',');
         Tcl_Size len;
         const char *str = Tcl_GetStringFromObj(elems[i], &len);
         json_string(tb, str, len);
      }

      tb_append(tb, ']');
      Tcl_DecrRefCount(result);
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(interp, result);
   return TCL_OK;

 usage:
   return syntax_error(sh, objv);
}

typedef struct {
   shell_signal_t *ss;
   type_t          type;     // Element type, NULL for Verilog logic
   unsigned        offset;   // First scalar sub-element
   unsigned        width;    // Number of scalar sub-elements
   bool            isstring; // Verilog string or array of these
   bool            isreal;   // Array of real numbers in Verilog
} shell_target_t;

static bool shell_array_bounds(type_t type, vlog_node_t v, int dim,
                               int64_t *left, bool *up, int64_t *length)
{
   if (v != NULL) {
      // Unpacked dimensions of a Verilog memory
      if (dim >= vlog_ranges(v))
         return false;

      vlog_node_t r = vlog_range(v, dim);
      int64_t right;
      if (!vlog_bounds(r, left, &right))
         return false;

      *up = *left < right;
      *length = vlog_size(r);
      return true;
   }
   else if (!type_is_array(type) || dimension_of(type) != 1
            || type_is_unconstrained(type)
            || !type_is_integer(index_type_of(type, 0)))
      return false;

   tree_t r = range_of(type, 0);
   int64_t low, high;
   if (!folded_bounds(r, &low, &high))
      return false;

   *up = (tree_subkind(r) == RANGE_TO);
   *left = *up ? low : high;
   *length = MAX(high - low + 1, 0);
   return true;
}

static const ffi_dim_t *shell_signal_dims(tcl_shell_t *sh,
                                          const shell_signal_t *ss)
{
   // Bounds stored with an array signal when they are not part of the type
   if (ss->scope->kind != SCOPE_INSTANCE
       || ss->scope->privdata == MPTR_INVALID)
      return NULL;

   type_t type = tree_type(ss->where);
   const unsigned char *context = *mptr_get(ss->scope->privdata);
   if (context == NULL || !type_is_array(type) || type_const_bounds(type))
      return NULL;

   const jit_layout_t *l = signal_layout_of(type);
   const layout_part_t *p = &(l->parts[l->nparts - 1]);
   if (p->class != LC_BOUNDS)
      return NULL;

   jit_handle_t handle = jit_lazy_compile(sh->jit, ss->scope->name);
   ident_t name;
   ptrdiff_t offset;
   for (int nth = 0; jit_get_frame_var_info(sh->jit, handle, nth, &name,
                                            &offset); nth++) {
      if (name == tree_ident(ss->where))
         return (const ffi_dim_t *)(context + offset + p->offset);
   }

   return NULL;
}

static unsigned shell_signal_width(tcl_shell_t *sh, const shell_signal_t *ss)
{
   // Number of scalars in the part of the signal the name stands for
   const unsigned full = signal_width(ss->signal);
   if (ss->where == ss->signal->where)
      return full;

   int64_t width;
   if (tree_kind(ss->where) == T_VERILOG) {
      vlog_node_t v = tree_vlog(ss->where);
      width = (int64_t)vlog_width(v) * vlog_size(v);
   }
   else {
      type_t type = tree_type(ss->where);
      const ffi_dim_t *dims;
      if (!type_is_array(type))
         width = 1;
      else if (type_const_bounds(type))
         width = layout_of(type)->size / layout_of(type_elem_recur(type))->size;
      else if ((dims = shell_signal_dims(sh, ss)) != NULL) {
         int ndims = 0;
         for (type_t t = type; type_is_array(t); t = type_elem(t))
            ndims += dimension_of(t);

         width = 1;
         for (int i = 0; i < ndims; i++)
            width *= ffi_array_length(dims[i].length);
      }
      else
         width = full - ss->offset;
   }

   return width <= full - ss->offset ? width : full - ss->offset;
}

static bool shell_is_verilog(rt_scope_t *scope)
{
   if (scope->kind != SCOPE_INSTANCE || tree_kind(scope->where) != T_BLOCK
       || tree_decls(scope->where) == 0)
      return false;

   tree_t hier = tree_decl(scope->where, 0);
   return tree_kind(hier) == T_HIER && tree_subkind(hier) == T_VERILOG;
}

static tree_t shell_port_net(rt_scope_t *scope, tree_t where)
{
   // The ports of a module instantiated from VHDL have an internal type:
   // use the declaration of the net or variable with the same name
   if (tree_kind(where) != T_PORT_DECL || !shell_is_verilog(scope))
      return where;

   const int ndecls = tree_decls(scope->where);
   for (int i = 1; i < ndecls; i++) {
      tree_t d = tree_decl(scope->where, i);
      if (tree_kind(d) == T_VERILOG && tree_ident(d) == tree_ident(where))
         return d;
   }

   return where;
}

static bool shell_vlog_has_strings(vlog_node_t v)
{
   vlog_node_t dt = vlog_get_type(v);
   return dt != NULL && vlog_kind(dt) == V_DATA_TYPE
      && vlog_subkind(dt) == DT_STRING;
}

static tree_t shell_signal_decl(rt_signal_t *s)
{
   return shell_port_net(s->parent, s->where);
}

static bool shell_get_target(tcl_shell_t *sh, const char *name,
                             shell_target_t *t)
{
   // An element of an array signal has one index per level of the
   // type after the signal name such as /uut/mem(5) or /uut/mem(5)(0)
   const char *index;
   shell_object_t *obj = shell_find_element(sh, name, &index);
   if (obj == NULL || *index == '.') {
      const char *slash = strrchr(name, '/');
      const int len = strcspn(slash ?: name, "([") + (slash ? slash - name : 0);
      const bool array = strchr(name + len, '.') == NULL;
      tcl_error(sh, "cannot find name '%.*s'", array ? len : INT_MAX, name);
      return false;
   }
   else if (obj->kind != SHELL_SIGNAL) {
      tcl_error(sh, "'%.*s' is not a signal", (int)(index - name), name);
      return false;
   }

   shell_signal_t *ss = container_of(obj, shell_signal_t, obj);

   tree_t where = shell_signal_decl(ss->signal);
   if ((tree_kind(where) == T_VERILOG) == (tree_kind(ss->where) == T_VERILOG))
      where = ss->where;

   vlog_node_t v = NULL;
   if (tree_kind(where) == T_VERILOG)
      v = tree_vlog(where);

   t->ss     = ss;
   t->type   = v == NULL ? tree_type(where)
      : signal_size(ss->signal) == sizeof(double) ? std_type(NULL, STD_REAL)
      : NULL;
   t->offset = ss->offset;
   t->width  = shell_signal_width(sh, ss);

   t->isstring = v != NULL && shell_vlog_has_strings(v)
      && t->width % 32 == 0;
   t->isreal = v != NULL && t->type == NULL && vlog_is_real(v)
      && t->width % 64 == 0;

   for (int dim = 0; *index != '\0'; dim++) {
      const char close = *index == '(' ? ')' : *index == '[' ? ']' : '\0';

      char *eptr = NULL;
      const long long ival = close ? strtoll(index + 1, &eptr, 10) : 0;
      if (close == '\0' || eptr == index + 1 || *eptr != close) {
         tcl_error(sh, "invalid index in '%s'", name);
         return false;
      }

      int64_t left, length;
      bool up;
      if (v != NULL && vlog_kind(v) != V_DATA_TYPE && dim == vlog_ranges(v)) {
         // Bits of a vector after the unpacked dimensions
         v = vlog_get_type(vlog_type(v));
         if (v == NULL || vlog_kind(v) != V_DATA_TYPE)
            v = NULL;
         dim = 0;
      }

      if ((v == NULL && t->type == NULL)
          || !shell_array_bounds(t->type, v, dim, &left, &up, &length)) {
         tcl_error(sh, "cannot index '%.*s'", (int)(index - name), name);
         return false;
      }

      const int64_t pos = up ? ival - left : left - ival;
      if (pos < 0 || pos >= length) {
         tcl_error(sh, "index %lld is out of range for '%.*s'", ival,
                   (int)(index - name), name);
         return false;
      }

      t->width /= length;
      t->offset += pos * t->width;

      if (v == NULL)
         t->type = type_elem(t->type);

      index = eptr + 1;
   }

   return true;
}

static bool shell_bit_map(type_t type, uint8_t map[4])
{
   // Encoding of the bits 0, 1, X and Z or 0xff if the type has none
   if (type == NULL) {
      // Verilog logic
      static const uint8_t vlog[4] = { 0, 1, 3, 2 };
      memcpy(map, vlog, 4);
      return true;
   }

   type_t elem = type_base_recur(type_is_array(type) ? type_elem(type) : type);
   if (!type_is_enum(elem))
      return false;

   memset(map, 0xff, 4);

   const int nlits = type_enum_literals(elem);
   for (int i = 0; i < nlits; i++) {
      ident_t id = tree_ident(type_enum_literal(elem, i));
      if (ident_len(id) != 3 || ident_char(id, 0) != '\'')
         continue;

      int bit;
      switch (ident_char(id, 1)) {
      case '0': bit = 0; break;
      case '1': bit = 1; break;
      case 'X': case 'x': bit = 2; break;
      case 'Z': case 'z': bit = 3; break;
      default: continue;
      }

      if (map[bit] == 0xff)
         map[bit] = i;
   }

   return map[0] != 0xff && map[1] != 0xff;
}

static bool shell_parse_digits(const char *str, size_t len, int radix,
                               text_buf_t *bits)
{
   // Digits of a memory file word or bit string literal with radix 2, 8
   // or 16 to the characters 0, 1, X and Z
   const int nbits = radix == 16 ? 4 : radix == 8 ? 3 : 1;

   for (size_t i = 0; i < len; i++) {
      const char c = str[i];
      int digit;
      if (c == '_')
         continue;
      else if (c == 'x' || c == 'X') {
         tb_repeat(bits, 'X', nbits);
         continue;
      }
      else if (c == 'z' || c == 'Z' || c == '?') {
         tb_repeat(bits, 'Z', nbits);
         continue;
      }
      else if (c >= '0' && c <= '9')
         digit = c - '0';
      else if (c >= 'a' && c <= 'f')
         digit = 10 + c - 'a';
      else if (c >= 'A' && c <= 'F')
         digit = 10 + c - 'A';
      else
         return false;

      if (digit >= radix)
         return false;

      for (int j = nbits - 1; j >= 0; j--)
         tb_append(bits, (digit >> j) & 1 ? '1' : '0');
   }

   return tb_len(bits) > 0;
}

static bool shell_map_bits(text_buf_t *bits, const uint8_t map[4],
                           unsigned width, uint8_t *values)
{
   // Fewer bits than the width are extended with zeros on the left and
   // more are allowed if the extra bits are zero
   const char *str = tb_get(bits);
   const size_t len = tb_len(bits);

   for (size_t i = 0; i + width < len; i++) {
      if (str[i] != '0')
         return false;
   }

   for (unsigned i = 0; i < width; i++) {
      const char c = i + len < width ? '0' : str[i + len - width];
      const int bit = c == '0' ? 0 : c == '1' ? 1 : c == 'X' ? 2 : 3;
      if (map[bit] == 0xff)
         return false;

      values[i] = map[bit];
   }

   return true;
}

static bool shell_parse_vlog_value(const char *str, text_buf_t *bits)
{
   // Bit string of a Verilog variable: 0101, "0101", X"A5", 8'hA5
   int radix = 2;
   const char *tick = strchr(str, '\'');
   if (tick != NULL) {
      switch (tick[1]) {
      case 'b': case 'B': radix = 2; break;
      case 'o': case 'O': radix = 8; break;
      case 'h': case 'H': radix = 16; break;
      default: return false;
      }

      str = tick + 2;
   }
   else if (str[0] != '\0' && str[1] == '"') {
      switch (str[0]) {
      case 'b': case 'B': radix = 2; break;
      case 'o': case 'O': radix = 8; break;
      case 'x': case 'X': radix = 16; break;
      default: return false;
      }

      str++;
   }

   size_t len = strlen(str);
   if (len >= 2 && str[0] == '"' && str[len - 1] == '"') {
      str++;
      len -= 2;
   }

   return shell_parse_digits(str, len, radix, bits);
}

static void *shell_target_value(tcl_shell_t *sh, const shell_target_t *t,
                                const char *name, const char *str,
                                const char *what)
{
   if (t->isstring && t->width == 32) {
      const vstring_t id = vstring_new(str, strlen(str));
      uint8_t *buf = xmalloc(32);
      for (int i = 0; i < 32; i++)
         buf[i] = (id >> (31 - i)) & 1;

      return buf;
   }
   else if (t->isreal && t->width == 64) {
      // Stored as the bits of the number
      parsed_value_t real;
      if (!parse_value(std_type(NULL, STD_REAL), str, &real)) {
         tcl_error(sh, "value '%s' is not valid for %s", str, name);
         return NULL;
      }

      uint64_t bits;
      memcpy(&bits, &(real.real), sizeof(bits));

      uint8_t *buf = xmalloc(64);
      for (int i = 0; i < 64; i++)
         buf[i] = (bits >> (63 - i)) & 1;

      return buf;
   }
   else if (t->type == NULL) {
      uint8_t map[4];
      shell_bit_map(NULL, map);

      if (vlog_is_net(tree_vlog(shell_signal_decl(t->ss->signal)))) {
         // Same encoding as a force statement
         for (int i = 0; i < ARRAY_LEN(map); i++)
            map[i] |= ST_STRONG;
      }

      LOCAL_TEXT_BUF bits = tb_new();
      uint8_t *buf = xmalloc(t->width);
      if (!shell_parse_vlog_value(str, bits)
          || !shell_map_bits(bits, map, t->width, buf)) {
         tcl_error(sh, "value '%s' is not valid for %s with %u bits",
                   str, name, t->width);
         free(buf);
         return NULL;
      }

      return buf;
   }

   parsed_value_t value;
   if (!parse_value(t->type, str, &value)) {
      tcl_error(sh, "value '%s' is not valid for type %s",
                str, type_pp(t->type));
      return NULL;
   }

   if (type_is_scalar(t->type)) {
      int64_t low, high;
      if (!type_is_real(t->type) && !type_is_none(t->type)
          && folded_bounds(range_of(t->type, 0), &low, &high)
          && (value.integer < low || value.integer > high)) {
         tcl_error(sh, "value '%s' is outside the range of type %s", str,
                   type_pp(t->type));
         return NULL;
      }

      uint8_t *buf = xmalloc(sizeof(value));
      memcpy(buf, &value, sizeof(value));
      return buf;
   }
   else if (type_is_character_array(t->type)) {
      if (value.enums->count != t->width) {
         tcl_error(sh, "expected %d elements for signal %s but have %d",
                   t->width, name, value.enums->count);
         free(value.enums);
         return NULL;
      }

      uint8_t *buf = xmalloc(t->width);
      memcpy(buf, value.enums->values, t->width);
      free(value.enums);
      return buf;
   }
   else {
      tcl_error(sh, "cannot %s signals of type %s", what, type_pp(t->type));
      return NULL;
   }
}

static bool shell_is_forced(rt_signal_t *s, unsigned offset, unsigned width,
                            bool all)
{
   // True if any or all of the scalars in the range are forced
   rt_nexus_t *n = &(s->nexus);
   for (int i = 0; i < s->n_nexus; i++, n = n->chain) {
      const unsigned first = n->offset / n->size;
      if (first >= offset + width || first + n->width <= offset)
         continue;
      else if ((n->flags & NET_F_FORCED) && !all)
         return true;
      else if (!(n->flags & NET_F_FORCED) && all)
         return false;
   }

   return all;
}

static release_mode_t shell_release_mode(rt_signal_t *s)
{
   // A Verilog variable with no driver keeps the forced value until it is
   // next assigned as after a release statement
   tree_t where = shell_signal_decl(s);
   if (tree_kind(where) != T_VERILOG || vlog_is_net(tree_vlog(where)))
      return RELEASE_RECOMPUTE;

   rt_nexus_t *n = &(s->nexus);
   for (int i = 0; i < s->n_nexus; i++, n = n->chain) {
      if (n->n_sources == 0)
         continue;

      for (rt_source_t *it = &(n->sources); it; it = it->chain_input) {
         if (it->tag == SOURCE_DRIVER || it->tag == SOURCE_PORT)
            return RELEASE_RECOMPUTE;
      }
   }

   return RELEASE_RETAIN;
}

static void shell_release(tcl_shell_t *sh, rt_signal_t *s, unsigned offset,
                          unsigned width)
{
   const release_mode_t mode = shell_release_mode(s);

   // Release only the forced parts of the range
   rt_nexus_t *n = &(s->nexus);
   for (int i = 0; i < s->n_nexus; i++, n = n->chain) {
      const unsigned first = n->offset / n->size;
      if (first >= offset + width || first + n->width <= offset)
         continue;
      else if (!(n->flags & NET_F_FORCED))
         continue;

      const unsigned lo = MAX(first, offset);
      const unsigned hi = MIN(first + n->width, offset + width);
      model_release(sh->model, s, lo, hi - lo, mode);
   }
}

static void shell_free_stimulus(rt_stimulus_t *st)
{
   free(st->times);
   free(st->values);
   free(st);
}

static void shell_free_force(shell_force_t *f)
{
   if (f->stimulus != NULL)
      shell_free_stimulus(f->stimulus);

   free(f->value);
   free(f->name);
}

static void shell_remove_force(tcl_shell_t *sh, unsigned index)
{
   // Later forces override earlier ones so the order is kept
   shell_force_t *f = &(sh->forces[index]);
   if (f->stimulus != NULL)
      model_stop_stimulus(sh->model, f->stimulus);

   shell_free_force(f);
   memmove(sh->forces + index, sh->forces + index + 1,
           (--sh->nforces - index) * sizeof(shell_force_t));
}

static void shell_drop_forces(tcl_shell_t *sh, rt_signal_t *s,
                              unsigned offset, unsigned width)
{
   // Forget the forces entered for parts of the released range
   for (unsigned i = 0; i < sh->nforces; ) {
      const shell_force_t *f = &(sh->forces[i]);
      if (sh->signals[f->signal].signal == s && f->offset >= offset
          && f->offset + f->width <= offset + width)
         shell_remove_force(sh, i);
      else
         i++;
   }
}

static void shell_drop_released(tcl_shell_t *sh)
{
   // Forget the forces that ended at their cancel time
   for (unsigned i = 0; i < sh->nforces; ) {
      const rt_stimulus_t *st = sh->forces[i].stimulus;
      if (st != NULL && st->released)
         shell_remove_force(sh, i);
      else
         i++;
   }
}

static void shell_cancel_stimuli(tcl_shell_t *sh, rt_signal_t *s,
                                 unsigned offset, unsigned width)
{
   // Nothing pending is left on any part of the range, what a stimulus has
   // forced up to now stays as with a force without times
   shell_drop_released(sh);

   for (unsigned i = 0; i < sh->nforces; ) {
      shell_force_t *f = &(sh->forces[i]);
      rt_stimulus_t *st = f->stimulus;
      if (st == NULL || st->signal != s || f->offset >= offset + width
          || f->offset + f->width <= offset) {
         i++;
         continue;
      }
      else if (st->current < 0) {   // No value applied yet
         shell_remove_force(sh, i);
         continue;
      }

      model_stop_stimulus(sh->model, st);

      const size_t size = f->width * signal_size(s);
      f->value = xmalloc(size);
      memcpy(f->value, st->values + st->current * size, size);

      shell_free_stimulus(st);
      f->stimulus = NULL;

      // Earlier forces of the same range are no longer of use
      const unsigned first = f->offset, last = f->offset + f->width;
      for (unsigned j = 0; j < i; ) {
         const shell_force_t *e = &(sh->forces[j]);
         if (sh->signals[e->signal].signal == s && e->offset >= first
             && e->offset + e->width <= last) {
            shell_remove_force(sh, j);
            i--;
         }
         else
            j++;
      }

      i++;
   }
}

static shell_force_t *shell_new_force(tcl_shell_t *sh, unsigned signal,
                                      unsigned offset, unsigned width)
{
   if (sh->nforces == sh->forcealloc) {
      sh->forcealloc = MAX(sh->forcealloc * 2, 8);
      sh->forces = xrealloc_array(sh->forces, sh->forcealloc,
                                  sizeof(shell_force_t));
   }

   shell_force_t *f = &(sh->forces[sh->nforces++]);
   *f = (shell_force_t){
      .signal = signal,
      .offset = offset,
      .width  = width,
   };
   return f;
}

static void shell_append_force(tcl_shell_t *sh, unsigned signal,
                               unsigned offset, unsigned width,
                               const uint8_t *value)
{
   const size_t size = width * signal_size(sh->signals[signal].signal);
   uint8_t *copy = xmalloc(size);
   memcpy(copy, value, size);

   shell_new_force(sh, signal, offset, width)->value = copy;
}

static void shell_add_force(tcl_shell_t *sh, const shell_target_t *t,
                            const uint8_t *value)
{
   // Remembered so that restart can apply the force again
   shell_cancel_stimuli(sh, t->ss->signal, t->offset, t->width);
   shell_drop_forces(sh, t->ss->signal, t->offset, t->width);
   shell_append_force(sh, t->ss - sh->signals, t->offset, t->width, value);
}

static bool shell_print_target(tcl_shell_t *sh, const shell_target_t *t,
                               const uint8_t *value, const shell_format_t *fmt,
                               text_buf_t *tb)
{
   if (t->isstring && t->width >= 32 && t->width % 32 == 0) {
      // The value is the number of an entry in the table of strings
      const unsigned count = t->width / 32;
      for (unsigned i = 0; i < count; i++) {
         const uint8_t *bits = value + t->offset + i * 32;
         vstring_t id = 0;
         for (int j = 0; j < 32; j++)
            id = (id << 1) | (bits[j] & 1);

         if (i > 0)
            tb_append(tb, ' ');

         size_t len;
         const char *str = vstring_get(id, &len);
         if (count > 1)
            tb_append(tb, '"');
         tb_catn(tb, str, len);
         if (count > 1)
            tb_append(tb, '"');
      }
      return true;
   }
   else if (t->isreal) {
      print_func_t *fn = printer_for(sh->printer, std_type(NULL, STD_REAL));
      const unsigned count = t->width / 64;
      for (unsigned i = 0; i < count; i++) {
         const uint8_t *ptr = value + t->offset + i * 64;
         uint64_t bits = 0;
         for (int j = 0; j < 64; j++)
            bits = (bits << 1) | (ptr[j] & 1);

         double real;
         memcpy(&real, &bits, sizeof(real));

         if (i > 0)
            tb_append(tb, ' ');
         tb_cat(tb, print_raw(fn, &real, sizeof(double), 0));
      }
      return true;
   }
   else if (t->type == NULL) {
      // Verilog logic as a binary string
      const unsigned count =
         fmt->limit > 0 ? MIN(t->width, fmt->limit) : t->width;
      for (unsigned i = 0; i < count; i++)
         tb_append(tb, "01zx"[value[t->offset + i] & 3]);
      if (count < t->width)
         tb_cat(tb, "...");
      return true;
   }

   const size_t size = signal_size(t->ss->signal);
   const uint8_t *data = value + t->offset * size;

   if (type_is_array(t->type)) {
      // Same layout as the elements of a variable
      type_t elem = type_elem(t->type);
      if (dimension_of(t->type) == 1 && shell_has_layout(elem)
          && type_const_bounds(elem) && layout_of(elem)->size > 0) {
         const int64_t length = t->width * size / layout_of(elem)->size;
         return shell_format_array(sh, t->type, data, length, fmt, tb);
      }
   }
   else {
      print_func_t *fn = printer_for(sh->printer, t->type);
      if (fn != NULL) {
         tb_cat(tb, print_raw(fn, data, t->width * size, fmt->flags));
         return true;
      }
   }

   tcl_error(sh, "cannot display type %s", type_pp(t->type));
   return false;
}

static shell_region_t *shell_find_region(tcl_shell_t *sh, const char *path,
                                         size_t len);
static shell_region_t *shell_inner_region(tcl_shell_t *sh, shell_region_t *r);
static shell_object_t *shell_lookup(tcl_shell_t *sh, const char *name,
                                    size_t len);
static void shell_scan_region(tcl_shell_t *sh, shell_region_t *r);
static bool shell_print_value(tcl_shell_t *sh, const shell_value_t *sv,
                              type_t type, const void *ptr,
                              const shell_format_t *fmt, text_buf_t *tb);

static const char *shell_format_target(tcl_shell_t *sh,
                                       const shell_target_t *t,
                                       const uint8_t *value)
{
   static __thread text_buf_t *tb = NULL;
   if (tb == NULL)
      tb = tb_new();
   else
      tb_rewind(tb);

   const shell_format_t fmt = { .elems = 256 };
   if (!shell_print_target(sh, t, value, &fmt, tb))
      return NULL;

   return tb_get(tb);
}

static const char examine_help[] =
   "Display current value of signals and other objects\n"
   "\n"
   "Syntax:\n"
   "  examine [options] <name>...\n"
   "  examine -all [options] <region or pattern>\n"
   "\n"
   "Note \"exa\" is an alias of this command.\n"
   "\n"
   "Options:\n"
   "  -radix <type>\tFormat as hexadecimal, decimal, or binary.\n"
   "  -json\tReply with a single line JSON object.\n"
   "  -<radix>\tAlias of \"-radix <radix>\".\n"
   "  -limit <n>\tCut values after this number of characters.\n"
   "  -all\tList of the values of all objects in a region.  The options -r "
   "and -kind and the order are those of \"find objects\".\n"
   "\n"
   "The name may be an element of an array such as /uut/mem(5).  Verilog "
   "variables are shown as binary strings.  Generics, constants, "
   "parameters and shared variables are named like signals and the "
   "constants and variables of a process as /uut/proc/count, with "
   "elements such as /uut/proc/rec.field(3).\n"
   "\n"
   "Examples:\n"
   "  examine /uut/foo\n"
   "  exa -hex sig\n"
   "  examine /uut/width /uut/proc/count\n";

static bool parse_radix(const char *str, print_flags_t *flags)
{
   if (strcmp(str, "binary") == 0 || strcmp(str, "bin") == 0
       || strcmp(str, "b") == 0) {
      *flags &= ~PRINT_F_RADIX;
      *flags |= PRINT_F_BIN;
      return true;
   }
   else if (strcmp(str, "-hexadecimal") == 0 || strcmp(str, "hex") == 0
            || strcmp(str, "h") == 0) {
      *flags &= ~PRINT_F_RADIX;
      *flags |= PRINT_F_HEX;
      return true;
   }
   else
      return false;
}

static const char *shell_kind_str(shell_kind_t kind)
{
   switch (kind) {
   case KIND_SIGNAL:     return "signal";
   case KIND_PORT:       return "port";
   case KIND_GENERIC:    return "generic";
   case KIND_CONSTANT:   return "constant";
   case KIND_PARAMETER:  return "parameter";
   case KIND_LOCALPARAM: return "localparam";
   case KIND_VARIABLE:   return "variable";
   default:              return "?";
   }
}

typedef struct {
   shell_format_t fmt;
   unsigned       kinds;
   bool           recursive;
   shell_region_t *outer;    // Component instance around the inner region
   shell_region_t *inner;
} shell_select_t;

typedef A(shell_object_t *) object_list_t;

static bool shell_parse_kinds(const char *str, unsigned *kinds)
{
   *kinds = 0;

   for (;;) {
      const size_t len = strcspn(str, ",");
      shell_kind_t kind = KIND_SIGNAL;
      for (; kind <= KIND_VARIABLE; kind <<= 1) {
         const char *name = shell_kind_str(kind);
         if (strlen(name) == len && strncmp(name, str, len) == 0)
            break;
      }

      if (kind > KIND_VARIABLE)
         return false;

      *kinds |= kind;

      if (str[len] == '\0')
         return true;

      str += len + 1;
   }
}

static bool shell_select_option(const char *opt, int *pos, int objc,
                                Tcl_Obj *const objv[], shell_select_t *sel)
{
   // Options that select objects and the format of their values
   if (strcmp(opt, "-r") == 0 || strcmp(opt, "-recursive") == 0) {
      sel->recursive = true;
      return true;
   }
   else if (*pos + 1 >= objc)
      return false;

   const char *arg = Tcl_GetString(objv[*pos]);
   if (strcmp(opt, "-kind") == 0) {
      if (!shell_parse_kinds(arg, &sel->kinds))
         return false;
   }
   else if (strcmp(opt, "-limit") == 0) {
      int limit;
      if (Tcl_GetIntFromObj(NULL, objv[*pos], &limit) != TCL_OK || limit < 0)
         return false;

      sel->fmt.limit = limit;
   }
   else if (strcmp(opt, "-radix") != 0 || !parse_radix(arg, &sel->fmt.flags))
      return false;

   (*pos)++;
   return true;
}

static bool shell_is_repeated(tcl_shell_t *sh, const shell_object_t *obj,
                              const shell_select_t *sel, const char *glob)
{
   // Ports and generics are declared again in the component instance
   if (sel->outer == NULL)
      return false;

   const char *name = istr(obj->path) + ident_len(sel->inner->obj.path);
   char *path LOCAL = xasprintf("%s%s", istr(sel->outer->obj.path), name);
   const shell_object_t *other = shell_lookup(sh, path, strlen(path));
   return other != NULL && other->kind == obj->kind
      && (glob == NULL || ident_glob(other->path, glob, -1));
}

static void shell_select_object(tcl_shell_t *sh, shell_object_t *obj,
                                const shell_select_t *sel,
                                const char *glob, object_list_t *list)
{
   unsigned kind;
   if (obj->kind == SHELL_VALUE)
      kind = container_of(obj, shell_value_t, obj)->kind;
   else {
      kind = KIND_SIGNAL;
      const shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
      if (ss->port != NULL || ss->vport != NULL)
         kind |= KIND_PORT;
   }

   if ((kind & (KIND_PORT | KIND_GENERIC | KIND_PARAMETER))
       && shell_is_repeated(sh, obj, sel, glob))
      return;

   if ((kind & sel->kinds) && (glob == NULL || ident_glob(obj->path, glob, -1)))
      APUSH(*list, obj);
}

static void shell_select_region(tcl_shell_t *sh, shell_region_t *r,
                                const shell_select_t *sel, const char *glob,
                                object_list_t *list)
{
   if (glob != NULL) {
      // Skip regions where nothing can match
      const size_t fixed = strcspn(glob, "*");
      size_t plen = ident_len(r->obj.path);
      if (r->scope->kind == SCOPE_ARRAY)
         plen--;   // The elements are /name(0)/ and not /name/(0)/
      plen = MIN(plen, fixed);
      if (strncmp(istr(r->obj.path), glob, plen) != 0)
         return;
   }

   for (unsigned i = r->first; i < r->first + r->count; i++)
      shell_select_object(sh, &(sh->signals[i].obj), sel, glob, list);

   // The elements of a record signal are in a region of their own
   for (unsigned i = r - sh->regions + 1; i < r->next;
        i = sh->regions[i].next) {
      if (is_signal_scope(sh->regions[i].scope))
         shell_select_region(sh, &(sh->regions[i]), sel, glob, list);
   }

   if (sel->kinds & ~(KIND_SIGNAL | KIND_PORT)) {
      shell_scan_region(sh, r);

      for (unsigned i = 0; i < r->nvalues; i++)
         shell_select_object(sh, &(r->values[i].obj), sel, glob, list);
   }

   // The objects of the design unit bound to a component belong to the
   // instance as well
   shell_select_t sub = *sel;
   shell_region_t *inner = shell_inner_region(sh, r);
   if (inner != NULL) {
      sub.outer = r;
      sub.inner = inner;
   }
   else if (!sel->recursive && glob == NULL)
      return;

   for (unsigned i = r - sh->regions + 1; i < r->next;
        i = sh->regions[i].next) {
      if (!is_signal_scope(sh->regions[i].scope))
         shell_select_region(sh, &(sh->regions[i]), &sub, glob, list);
   }
}

static shell_region_t *shell_named_region(tcl_shell_t *sh, const char *name)
{
   // The slash at the end may be left out
   const size_t len = strlen(name);
   shell_region_t *r = shell_find_region(sh, name, len);
   if (r == NULL && len > 0) {
      char *path LOCAL = xasprintf("%s/", name);
      r = shell_find_region(sh, path, len + 1);
   }

   const char *below;
   if (r == NULL && (below = shell_below_top(sh, name)) != NULL)
      r = shell_named_region(sh, below);

   return r;
}

static bool shell_select_objects(tcl_shell_t *sh, const char *name,
                                 const shell_select_t *sel,
                                 object_list_t *list)
{
   if (strchr(name, '*') != NULL) {
      char *elem LOCAL = shell_element_path(sh, name);
      for (unsigned i = 0; i < sh->nregions; i = sh->regions[i].next)
         shell_select_region(sh, &(sh->regions[i]), sel, elem ?: name, list);

      const char *below;
      if (list->count == 0 && (below = shell_below_top(sh, name)) != NULL)
         return shell_select_objects(sh, below, sel, list);

      return true;
   }

   shell_region_t *r = shell_named_region(sh, name);
   if (r != NULL) {
      shell_select_region(sh, r, sel, NULL, list);
      return true;
   }

   // Constants and variables of one process
   const char *slash = strrchr(name, '/');
   if (slash != NULL)
      r = shell_find_region(sh, name, slash - name + 1);

   for (; r != NULL; r = shell_inner_region(sh, r)) {
      bool found = false;
      for (int i = 0; i < r->scope->procs.count; i++) {
         rt_proc_t *proc = r->scope->procs.items[i];
         if (strcmp(shell_proc_name(proc), slash + 1) != 0)
            continue;
         else if (tree_kind(proc->where) == T_VERILOG
                  && vlog_kind(tree_vlog(proc->where)) == V_PORT_MAP)
            continue;   // Has the name of the port

         found = true;
         shell_scan_region(sh, r);

         for (unsigned j = 0; j < r->nvalues; j++) {
            if (r->values[j].proc == proc)
               shell_select_object(sh, &(r->values[j].obj), sel, NULL, list);
         }
      }

      if (found)
         return true;
   }

   shell_object_t *obj = get_object(sh, name);
   if (obj == NULL)
      return false;

   shell_select_object(sh, obj, sel, NULL, list);
   return true;
}

static bool shell_print_object(tcl_shell_t *sh, shell_object_t *obj,
                               const shell_format_t *fmt, text_buf_t *tb)
{
   tb_rewind(tb);

   if (obj->kind == SHELL_VALUE) {
      shell_value_t *sv = container_of(obj, shell_value_t, obj);
      type_t type = sv->decl != NULL ? tree_type(sv->decl) : NULL;
      return shell_print_value(sh, sv, type, shell_value_data(sv), fmt, tb);
   }

   shell_target_t t;
   return shell_get_target(sh, istr(obj->path), &t)
      && shell_print_target(sh, &t, signal_value(t.ss->signal), fmt, tb);
}

static void shell_json_value(tcl_shell_t *sh, shell_object_t *obj,
                             const shell_format_t *fmt, text_buf_t *value,
                             text_buf_t *tb)
{
   if (shell_print_object(sh, obj, fmt, value))
      json_string(tb, tb_get(value), tb_len(value));
   else
      tb_cat(tb, "null");
}

static int shell_examine_all(tcl_shell_t *sh, const char *name,
                             const shell_select_t *sel, bool json)
{
   object_list_t list = AINIT;
   if (!shell_select_objects(sh, name, sel, &list))
      return TCL_ERROR;

   LOCAL_TEXT_BUF tb = tb_new();
   LOCAL_TEXT_BUF value = tb_new();
   Tcl_Obj *result = Tcl_NewListObj(0, NULL);

   if (json) {
      json_begin(tb);
      json_now(sh, tb);
      json_key(tb, "values");
      tb_append(tb, '[');
   }

   for (int i = 0; i < list.count; i++) {
      if (json) {
         if (i > 0)
            tb_append(tb, ',');
         shell_json_value(sh, list.items[i], &sel->fmt, value, tb);
      }
      else {
         if (!shell_print_object(sh, list.items[i], &sel->fmt, value))
            tb_rewind(value);

         Tcl_Obj *str = Tcl_NewStringObj(tb_get(value), tb_len(value));
         Tcl_ListObjAppendElement(sh->interp, result, str);
      }
   }

   ACLEAR(list);

   if (json) {
      Tcl_DecrRefCount(result);
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(sh->interp, result);
   return TCL_OK;
}

static bool shell_examine_value(tcl_shell_t *sh, const char *name,
                                const shell_format_t *fmt, text_buf_t *tb)
{
   shell_value_t *sv;
   const char *suffix;
   if ((sv = shell_get_value(sh, name, &suffix)) != NULL) {
      type_t type = sv->decl != NULL ? tree_type(sv->decl) : NULL;
      const void *ptr = shell_value_data(sv);
      if (!shell_select(sh, name, suffix, &type, &ptr))
         return false;
      else if (!shell_print_value(sh, sv, type, ptr, fmt, tb)) {
         if (type != NULL)
            tcl_error(sh, "cannot display type %s", type_pp(type));
         else
            tcl_error(sh, "cannot display '%s'", name);
         return false;
      }

      return true;
   }

   shell_target_t t;
   if (!shell_get_target(sh, name, &t))
      return false;

   return shell_print_target(sh, &t, signal_value(t.ss->signal), fmt, tb);
}

static int shell_cmd_examine(ClientData cd, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   LOCAL_TEXT_BUF value = tb_new();
   shell_select_t sel = { .kinds = ~0, .fmt = { .limit = SIZE_MAX } };
   bool json = false, all = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (parse_radix(opt + 1, &sel.fmt.flags))
         continue;
      else if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-all") == 0)
         all = true;
      else if (!shell_select_option(opt, &pos, objc, objv, &sel))
         goto usage;
   }

   if (sel.fmt.limit == SIZE_MAX)
      sel.fmt.limit = all ? 1024 : 0;   // As for find objects

   if (all && pos + 1 == objc)
      return shell_examine_all(sh, Tcl_GetString(objv[pos]), &sel, json);
   else if (all || sel.recursive || sel.kinds != ~0 || pos == objc)
      goto usage;

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_key(tb, "values");
      tb_append(tb, '[');

      for (int i = 0; pos < objc; pos++, i++) {
         const char *name = Tcl_GetString(objv[pos]);
         tb_rewind(value);
         if (!shell_examine_value(sh, name, &sel.fmt, value))
            return TCL_ERROR;

         if (i > 0)
            tb_append(tb, ',');
         tb_cat(tb, "{\"name\":");
         json_string(tb, name, strlen(name));
         tb_cat(tb, ",\"value\":");
         json_string(tb, tb_get(value), tb_len(value));
         tb_append(tb, '}');
      }

      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   const int count = objc - pos;
   Tcl_Obj *list = Tcl_NewListObj(0, NULL);

   for (; pos < objc; pos++) {
      tb_rewind(value);
      if (!shell_examine_value(sh, Tcl_GetString(objv[pos]), &sel.fmt, value)) {
         Tcl_DecrRefCount(list);
         return TCL_ERROR;
      }

      Tcl_Obj *str = Tcl_NewStringObj(tb_get(value), tb_len(value));
      if (count == 1) {
         Tcl_DecrRefCount(list);
         list = str;
      }
      else
         Tcl_ListObjAppendElement(interp, list, str);
   }

   Tcl_SetObjResult(interp, list);
   return TCL_OK;

 usage:
   return syntax_error(sh, objv);
}

static void shell_put_loc(tcl_shell_t *sh, Tcl_Obj *d, const char *prefix,
                          const loc_t *loc, bool column)
{
   const char *file = loc_file_str(loc);
   if (loc_invalid_p(loc) || file == NULL)
      return;

   char key[32];
   checked_sprintf(key, sizeof(key), "%sfile", prefix);
   tcl_dict_put(sh, d, key, Tcl_NewStringObj(file, -1));
   checked_sprintf(key, sizeof(key), "%sline", prefix);
   tcl_dict_put(sh, d, key, Tcl_NewIntObj(loc->first_line));

   if (column && loc->first_column != COLUMN_INVALID) {
      checked_sprintf(key, sizeof(key), "%scolumn", prefix);
      tcl_dict_put(sh, d, key, Tcl_NewIntObj(loc->first_column + 1));
   }
}

static void shell_describe_location(tcl_shell_t *sh, Tcl_Obj *d,
                                    shell_object_t *obj)
{
   if (obj->kind == SHELL_SIGNAL) {
      // Elements of a composite signal belong to its declaration
      shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
      tree_t decl = ss->where;
      for (rt_scope_t *s = ss->scope; is_signal_scope(s); s = s->parent)
         decl = s->where;

      shell_put_loc(sh, d, "", tree_loc(decl), true);
      return;
   }
   else if (obj->kind == SHELL_VALUE) {
      shell_value_t *sv = container_of(obj, shell_value_t, obj);
      const loc_t *loc = sv->decl ? tree_loc(sv->decl) : vlog_loc(sv->vlog);
      shell_put_loc(sh, d, "", loc, true);
      return;
   }

   rt_scope_t *scope = container_of(obj, shell_region_t, obj)->scope;
   if (is_signal_scope(scope)) {
      // A composite signal
      for (; is_signal_scope(scope->parent); scope = scope->parent)
         ;
      shell_put_loc(sh, d, "", tree_loc(scope->where), true);
      return;
   }

   tree_t block = scope->where;
   if (tree_kind(block) != T_BLOCK || tree_decls(block) == 0)
      return;

   tree_t hier = tree_decl(block, 0);
   if (tree_kind(hier) != T_HIER)
      return;
   else if (tree_subkind(hier) == T_COMPONENT && tree_stmts(block) > 0) {
      // The implicit block of a component instance holds the bound unit
      tree_t inner = tree_stmt(block, 0);
      if (tree_kind(inner) == T_BLOCK && tree_decls(inner) > 0
          && tree_kind(tree_decl(inner, 0)) == T_HIER)
         hier = tree_decl(inner, 0);
   }

   // The design unit of an instance, the label of a block or generate
   // statement otherwise
   tree_t unit = tree_ref(hier);
   LOCAL_TEXT_BUF tb = tb_new();
   if (tree_kind(unit) == T_ARCH) {
      tb_istr(tb, ident_runtil(tree_ident(unit), '-'));
      tb_append(tb, '(');
      tb_istr(tb, ident_rfrom(tree_ident(unit), '-'));
      tb_append(tb, ')');
   }
   else
      tb_istr(tb, tree_ident(unit));
   tb_downcase(tb);

   tcl_dict_put(sh, d, "unit", Tcl_NewStringObj(tb_get(tb), tb_len(tb)));
   shell_put_loc(sh, d, "unit_", tree_loc(unit), false);

   if (scope != sh->root)
      shell_put_loc(sh, d, "inst_", tree_loc(block), false);
}

static type_t shell_index_type(rt_scope_t *scope, int nth)
{
   // Type of one of the indexes of an array of records
   for (type_t t = tree_type(scope->where); type_is_array(t);
        t = type_elem(t)) {
      const int ndims = dimension_of(t);
      if (nth < ndims)
         return index_type_of(t, nth);

      nth -= ndims;
   }

   return NULL;
}

static bool shell_index_literal(type_t type, const char *str, size_t len,
                                text_buf_t *tb)
{
   if (type == NULL || !type_is_enum(type))
      return false;

   type_t base = type_base_recur(type);
   const int nlits = type_enum_literals(base);
   for (int i = 0; i < nlits; i++) {
      ident_t id = tree_ident(type_enum_literal(base, i));
      if (ident_len(id) == len
          && (*str == '\'' ? strncmp(istr(id), str, len)
              : strncasecmp(istr(id), str, len)) == 0) {
         tb_printf(tb, "%d", i);
         return true;
      }
   }

   return false;
}

static const char *shell_simple_name(const char *str, text_buf_t *tb)
{
   // Read the name of a VHDL object up to its indexes and record fields
   const char *end = *str == '\\' ? scan_extended_name(str) : NULL;
   if (end == NULL) {
      const size_t len = strcspn(str, "([.");
      tb_catn(tb, str, len);
      return str + len;
   }

   for (const char *p = str; p < end; p++) {
      tb_append(tb, *p);
      if (p > str && *p == '\\' && p[1] == '\\')
         p++;   // Only written twice in the source
   }

   return end;
}

static bool shell_in_verilog(tcl_shell_t *sh, const char *path, size_t len)
{
   // Language of the innermost region around the path
   for (; len > 0; len--) {
      if (path[len - 1] != '/')
         continue;

      ident_t id = ident_new_n(path, len);
      shell_object_t *obj = hash_get(sh->namemap, id);
      if (obj == NULL)
         obj = hash_get(sh->namemap, ident_downcase(id));

      if (obj == NULL || obj->kind != SHELL_REGION)
         continue;

      rt_scope_t *scope = container_of(obj, shell_region_t, obj)->scope;
      return shell_is_verilog(scope);
   }

   return false;
}

static char *shell_element_path(tcl_shell_t *sh, const char *name)
{
   // Elements of composite signals are in regions with names such as
   // /mem(5)/data: translate other ways to write them.  The path of an
   // escaped identifier in Verilog has neither the backslash nor the space
   // after it.  Returns NULL if there is nothing to translate.
   if (strpbrk(name, "([.\\") == NULL)
      return NULL;

   LOCAL_TEXT_BUF tb = tb_new();
   for (const char *p = name; *p != '\0'; ) {
      if (*p == '\\' && tb_len(tb) > 0
          && tb_get(tb)[tb_len(tb) - 1] == '/') {
         if (shell_in_verilog(sh, tb_get(tb), tb_len(tb))) {
            const size_t len = strcspn(++p, " \t\r\n");
            tb_catn(tb, p, len);
            p += len;
            p += strspn(p, " \t\r\n");
         }
         else if (scan_extended_name(p) != NULL)
            p = shell_simple_name(p, tb);
         else
            tb_append(tb, *p++);
         continue;
      }
      else if (*p == '.') {
         tb_append(tb, '/');
         p++;
         continue;
      }
      else if (*p != '(' && *p != '[') {
         tb_append(tb, *p++);
         continue;
      }

      const size_t base = tb_len(tb);
      tb_append(tb, '/');
      ident_t id = ident_new(tb_get(tb));
      tb_trim(tb, base);

      shell_object_t *obj = hash_get(sh->namemap, id);
      if (obj == NULL)
         obj = hash_get(sh->namemap, ident_downcase(id));

      rt_scope_t *scope = NULL;
      if (obj != NULL && obj->kind == SHELL_REGION)
         scope = container_of(obj, shell_region_t, obj)->scope;

      if (scope == NULL || scope->kind != SCOPE_ARRAY) {
         tb_append(tb, *p++);
         continue;
      }

      for (int nth = 0; *p == '(' || *p == '['; p++) {
         const char close = *p == '(' ? ')' : ']';
         char sep = '(';
         do {
            for (p++; *p == ' '; p++);

            size_t len = strcspn(p, *p == '\'' ? " " : ",)] ");
            if (*p == '\'' && p[1] != '\0' && p[2] == '\'')
               len = 3;

            tb_append(tb, sep);
            sep = ',';

            type_t type = shell_index_type(scope, nth++);
            if (!shell_index_literal(type, p, len, tb))
               tb_catn(tb, p, len);

            for (p += len; *p == ' '; p++);
         } while (*p == ',');

         if (*p != close)
            return NULL;

         tb_append(tb, ')');
      }
   }

   return strcmp(tb_get(tb), name) != 0 ? tb_claim(tb) : NULL;
}

static shell_object_t *shell_lookup(tcl_shell_t *sh, const char *name,
                                    size_t len)
{
   if (len == 0)
      return NULL;

   // The same spelling first, then without regard to case
   ident_t id = ident_new_n(name, len);
   shell_object_t *obj = hash_get(sh->namemap, id);
   if (obj != NULL)
      return obj;

   ident_t lower = ident_downcase(id);
   if (lower != id && (obj = hash_get(sh->namemap, lower)) != NULL)
      return obj;
   else if (sh->foldmap != NULL
            && (obj = hash_get(sh->foldmap, lower)) != NULL)
      return obj;

   char *copy LOCAL = xstrndup(name, len);
   char *elem LOCAL = shell_element_path(sh, copy);
   return elem != NULL ? shell_lookup(sh, elem, strlen(elem)) : NULL;
}

static void shell_add_object(tcl_shell_t *sh, shell_object_t *obj)
{
   // Names in the design hide those of VHDL packages
   if (((obj->kind == SHELL_REGION
         && container_of(obj, shell_region_t, obj) - sh->regions
         >= sh->nregions)
        || (obj->kind == SHELL_SIGNAL
            && container_of(obj, shell_signal_t, obj) - sh->signals
            >= sh->nsignals))
       && hash_get(sh->namemap, obj->path) != NULL)
      return;

   hash_put(sh->namemap, obj->path, obj);

   // Only paths with one of several names that differ in case
   ident_t lower = ident_downcase(obj->path);
   if (lower == obj->path)
      return;

   if (sh->foldmap == NULL)
      sh->foldmap = hash_new(64);

   if (hash_get(sh->foldmap, lower) == NULL)
      hash_put(sh->foldmap, lower, obj);
}

typedef struct {
   hash_t *map;     // Spelling of each name in lower case
   bool    upper;
   bool    lower;
} shell_names_t;

#define SEVERAL_NAMES ((void *)-1)

static void shell_check_name(shell_names_t *names, ident_t id)
{
   for (const char *p = istr(id); *p != '\0'; p++) {
      names->upper |= tolower_iso88591(*p) != *p;
      names->lower |= toupper_iso88591(*p) != *p;
   }
}

static void shell_add_name(shell_names_t *names, ident_t id)
{
   if (names->map == NULL) {
      shell_check_name(names, id);
      return;
   }

   ident_t lower = ident_downcase(id), exist = hash_get(names->map, lower);
   if (exist == NULL)
      hash_put(names->map, lower, id);
   else if (exist != id)
      hash_put(names->map, lower, SEVERAL_NAMES);
}

static bool shell_need_names(shell_names_t *names, int count)
{
   // Names can only differ in case if both cases are used, which is never
   // so for basic identifiers in VHDL
   if (names->map != NULL || !names->upper || !names->lower)
      return false;

   names->map = hash_new(MAX(16, count * 2));
   return true;
}

static ident_t shell_unique_name(const shell_names_t *names, ident_t id)
{
   // Names are printed in lower case unless another one in the region is
   // only different in case
   ident_t lower = ident_downcase(id);
   if (names->map != NULL && hash_get(names->map, lower) == SEVERAL_NAMES)
      return id;

   return lower;
}

static void shell_free_names(shell_names_t *names)
{
   if (names->map != NULL)
      hash_free(names->map);
}

static void shell_object_names(rt_scope_t *scope, shell_names_t *names)
{
   *names = (shell_names_t){};

   do {
      for (int i = 0; i < scope->signals.count; i++) {
         rt_signal_t *s = scope->signals.items[i];
         if (!(s->shared.flags & SIG_F_HIDDEN))
            shell_add_name(names, tree_ident(s->where));
      }

      for (int i = 0; i < scope->aliases.count; i++)
         shell_add_name(names, tree_ident(scope->aliases.items[i]->where));

      if (is_signal_scope(scope) || tree_kind(scope->where) != T_BLOCK)
         continue;

      const int ndecls = tree_decls(scope->where);
      for (int i = 0; i < ndecls; i++) {
         tree_t d = tree_decl(scope->where, i);
         switch (tree_kind(d)) {
         case T_VERILOG:
            if (vlog_kind(tree_vlog(d)) == V_LOCALPARAM
                || vlog_is_handle_object(tree_vlog(d)))
               shell_add_name(names, vlog_ident(tree_vlog(d)));
            break;
         case T_CONST_DECL:
         case T_VAR_DECL:
            shell_add_name(names, tree_ident(d));
            break;
         default:
            break;
         }
      }
   } while (shell_need_names(names, scope->signals.count));
}

static void shell_region_names(rt_scope_t *scope, shell_names_t *names)
{
   *names = (shell_names_t){};

   do {
      for (int i = 0; i < scope->children.count; i++)
         shell_add_name(names, tree_ident(scope->children.items[i]->where));
   } while (shell_need_names(names, scope->children.count));
}

static shell_region_t *shell_inner_region(tcl_shell_t *sh, shell_region_t *r)
{
   // The implicit block of a component instance only holds the block of the
   // bound design unit.  There is just one scope for both in waveforms.
   tree_t block = r->scope->where;
   if (r->scope->kind != SCOPE_INSTANCE || tree_kind(block) != T_BLOCK
       || tree_decls(block) == 0 || tree_stmts(block) == 0)
      return NULL;

   tree_t hier = tree_decl(block, 0);
   if (tree_kind(hier) != T_HIER || tree_subkind(hier) != T_COMPONENT)
      return NULL;

   for (unsigned i = r - sh->regions + 1; i < r->next;
        i = sh->regions[i].next) {
      if (sh->regions[i].scope->where == tree_stmt(block, 0))
         return &(sh->regions[i]);
   }

   return NULL;
}

static shell_object_t *shell_find_inner(tcl_shell_t *sh, const char *name,
                                        size_t len, size_t start)
{
   // Look for a path without the names of the blocks inside component
   // instances, which is the path in waveforms.  Only blocks after the start
   // are added.
   for (size_t pos = len - 1; pos > start; pos--) {
      if (name[pos - 1] != '/')
         continue;

      shell_object_t *obj = shell_lookup(sh, name, pos);
      if (obj == NULL || obj->kind != SHELL_REGION)
         continue;

      shell_region_t *r = container_of(obj, shell_region_t, obj);
      if ((r = shell_inner_region(sh, r)) == NULL)
         continue;

      char *path LOCAL =
         xasprintf("%s%.*s", istr(r->obj.path), (int)(len - pos), name + pos);
      const size_t plen = strlen(path);
      if ((obj = shell_find_exact(sh, path)) != NULL
          || (obj = shell_lookup(sh, path, plen)) != NULL
          || (obj = shell_find_inner(sh, path, plen,
                                     ident_len(r->obj.path) - 1)) != NULL)
         return obj;
   }

   return NULL;
}

static shell_region_t *shell_find_region(tcl_shell_t *sh, const char *path,
                                         size_t len)
{
   if (len == 0)
      return NULL;

   shell_object_t *obj = shell_lookup(sh, path, len)
      ?: shell_find_inner(sh, path, len, 0);
   if (obj == NULL || obj->kind != SHELL_REGION)
      return NULL;

   return container_of(obj, shell_region_t, obj);
}

static shell_value_t *shell_add_value(shell_region_t *r, rt_proc_t *proc,
                                      const char *name, shell_kind_t kind)
{
   if (r->nvalues % 16 == 0)
      r->values = xrealloc_array(r->values, r->nvalues + 16,
                                 sizeof(shell_value_t));

   LOCAL_TEXT_BUF tb = tb_new();
   tb_istr(tb, r->obj.path);
   if (proc != NULL)
      tb_printf(tb, "%s/", shell_proc_name(proc));
   tb_cat(tb, name);

   shell_value_t *sv = &(r->values[r->nvalues++]);
   *sv = (shell_value_t){
      .obj = {
         .kind = SHELL_VALUE,
         .name = ident_new(name),
         .path = ident_new(tb_get(tb)),
      },
      .kind   = kind,
      .scope  = r->scope,
      .proc   = proc,
      .offset = -1,
   };
   return sv;
}

static bool shell_is_localparam(tree_t block, vlog_node_t v)
{
   // Parameters are replaced by local parameters when a module is
   // instantiated: look at the declaration in the library
   tree_t hier = tree_decl(block, 0);
   if (tree_kind(hier) != T_HIER)
      return false;

   ident_t qual = tree_ident(tree_ref(hier));
   ident_t lib_i = ident_runtil(qual, '.');
   if (lib_i == qual)
      return true;    // Generate block

   lib_t lib = lib_find(lib_i);
   object_t *obj = lib != NULL ? lib_get_generic(lib, qual, NULL) : NULL;
   vlog_node_t mod = obj != NULL ? vlog_from_object(obj) : NULL;
   if (mod == NULL || vlog_kind(mod) != V_MODULE)
      return false;

   const int ndecls = vlog_decls(mod);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(mod, i);
      if (vlog_kind(d) == V_LOCALPARAM && vlog_ident(d) == vlog_ident(v))
         return true;
   }

   return false;
}

static void shell_scan_decls(tcl_shell_t *sh, shell_region_t *r,
                             rt_proc_t *proc, tree_t container,
                             const shell_names_t *names)
{
   const int ndecls = tree_decls(container);
   for (int i = 0; i < ndecls; i++) {
      tree_t d = tree_decl(container, i);
      switch (tree_kind(d)) {
      case T_CONST_DECL:
      case T_VAR_DECL:
         {
            const char *name = istr(shell_unique_name(names, tree_ident(d)));
            const shell_kind_t kind =
               tree_kind(d) == T_CONST_DECL ? KIND_CONSTANT : KIND_VARIABLE;
            shell_add_value(r, proc, name, kind)->decl = d;
         }
         break;
      case T_VERILOG:
         {
            vlog_node_t v = tree_vlog(d);
            shell_kind_t kind;
            if (vlog_is_handle_object(v))
               kind = KIND_VARIABLE;
            else if (vlog_kind(v) != V_LOCALPARAM)
               break;
            else
               kind = shell_is_localparam(container, v)
                  ? KIND_LOCALPARAM : KIND_PARAMETER;

            const char *name = istr(shell_unique_name(names, vlog_ident(v)));
            shell_add_value(r, proc, name, kind)->vlog = v;
         }
         break;
      default:
         break;
      }
   }
}

typedef A(vlog_node_t) vlog_list_t;

static void shell_vlog_local_cb(vlog_node_t v, void *ctx)
{
   vlog_list_t *list = ctx;
   switch (vlog_kind(v)) {
   case V_LOCAL_DECL:
   case V_VAR_DECL:
      // The parser adds variables for sampled value functions
      if (strncmp(istr(vlog_ident(v)), "past#", 5) != 0)
         APUSH(*list, v);
      break;
   default:
      break;
   }
}

static int shell_compare_loc(const void *a, const void *b)
{
   const loc_t *la = vlog_loc(*(vlog_node_t *)a);
   const loc_t *lb = vlog_loc(*(vlog_node_t *)b);
   if (la->first_line != lb->first_line)
      return la->first_line < lb->first_line ? -1 : 1;
   else
      return la->first_column < lb->first_column ? -1
         : la->first_column > lb->first_column;
}

static void shell_scan_vlog_locals(tcl_shell_t *sh, shell_region_t *r,
                                   rt_proc_t *proc)
{
   // Variables declared in the blocks and loops of a procedure: the same
   // name may be declared several times
   vlog_list_t list = AINIT;
   vlog_visit(tree_vlog(proc->where), shell_vlog_local_cb, &list);
   qsort(list.items, list.count, sizeof(vlog_node_t), shell_compare_loc);

   shell_names_t names = {};
   do {
      for (int i = 0; i < list.count; i++)
         shell_add_name(&names, vlog_ident(list.items[i]));
   } while (shell_need_names(&names, list.count));

   for (int i = 0; i < list.count; i++) {
      ident_t id = vlog_ident(list.items[i]);

      int nth = 0, total = 0;
      for (int j = 0; j < list.count; j++) {
         if (vlog_ident(list.items[j]) == id) {
            nth += j < i;
            total++;
         }
      }

      LOCAL_TEXT_BUF tb = tb_new();
      tb_istr(tb, shell_unique_name(&names, id));
      if (nth > 0)
         tb_printf(tb, "#%d", nth + 1);

      shell_value_t *sv = shell_add_value(r, proc, tb_get(tb), KIND_VARIABLE);
      sv->vlog = list.items[i];

      int found = 0;
      ident_t name;
      ptrdiff_t offset;
      for (int j = 0; jit_get_frame_var_info(sh->jit, proc->closure.handle, j,
                                             &name, &offset); j++) {
         if (name == id && found++ == nth)
            sv->offset = offset;
      }

      if (found != total)
         sv->offset = -1;
   }

   shell_free_names(&names);
   ACLEAR(list);
}

static void shell_find_offsets(tcl_shell_t *sh, shell_value_t *values,
                               unsigned count, jit_handle_t handle)
{
   // Location of the variables in the frame of the block or process
   if (count == 0)
      return;

   hash_t *map = hash_new(count * 2);
   for (unsigned i = 0; i < count; i++) {
      if (values[i].decl != NULL)
         hash_put(map, tree_ident(values[i].decl), &(values[i]));
      else if (values[i].kind == KIND_VARIABLE)
         hash_put(map, vlog_ident(values[i].vlog), &(values[i]));
   }

   ident_t name;
   ptrdiff_t offset;
   for (int nth = 0; jit_get_frame_var_info(sh->jit, handle, nth, &name,
                                            &offset); nth++) {
      shell_value_t *sv = name != NULL ? hash_get(map, name) : NULL;
      if (sv != NULL)
         sv->offset = offset;
   }

   hash_free(map);
}

static void shell_scan_region(tcl_shell_t *sh, shell_region_t *r)
{
   // Generics, constants, parameters and variables are only looked up when
   // a command first needs those of the region
   if (r->scanned)
      return;

   r->scanned = true;

   tree_t block = r->scope->where;
   if (is_signal_scope(r->scope) || tree_kind(block) != T_BLOCK)
      return;

   shell_names_t names;
   shell_object_names(r->scope, &names);

   const int ngenerics = tree_generics(block);
   for (int i = 0; i < ngenerics; i++) {
      tree_t g = tree_generic(block, i);
      if (tree_class(g) == C_CONSTANT) {
         const char *name = istr(ident_downcase(tree_ident(g)));
         shell_add_value(r, NULL, name, KIND_GENERIC)->decl = g;
      }
   }

   shell_scan_decls(sh, r, NULL, block, &names);
   shell_free_names(&names);

   bool stored = false;
   for (unsigned i = 0; i < r->nvalues; i++)
      stored |= r->values[i].decl != NULL
         || r->values[i].kind == KIND_VARIABLE;

   if (stored) {
      ident_t name = r->scope->name;
      tree_t hier = tree_decl(block, 0);
      if (tree_kind(hier) == T_HIER && tree_kind(tree_ref(hier)) == T_VERILOG)
         name = vlog_ident(tree_vlog(tree_ref(hier)));

      shell_find_offsets(sh, r->values, r->nvalues,
                         jit_lazy_compile(sh->jit, name));
   }

   for (int i = 0; i < r->scope->procs.count; i++) {
      rt_proc_t *proc = r->scope->procs.items[i];
      const unsigned first = r->nvalues;
      switch (tree_kind(proc->where)) {
      case T_PROCESS:
         shell_scan_decls(sh, r, proc, proc->where, &(shell_names_t){});
         shell_find_offsets(sh, r->values + first, r->nvalues - first,
                            proc->closure.handle);
         break;
      case T_VERILOG:
         shell_scan_vlog_locals(sh, r, proc);
         break;
      default:
         break;
      }
   }

   for (unsigned i = 0; i < r->nvalues; i++) {
      shell_object_t *obj = &(r->values[i].obj);
      if (hash_get(sh->namemap, obj->path) == NULL)
         shell_add_object(sh, obj);
   }
}

static shell_object_t *shell_find_exact(tcl_shell_t *sh, const char *name)
{
   if (*name == '\0')
      return NULL;

   ident_t id = ident_new(name);
   shell_object_t *obj = hash_get(sh->namemap, id);
   if (obj != NULL)
      return obj;

   // Look for <region>/<name> and <region>/<process>/<name>
   const char *slash = strrchr(name, '/');
   if (slash == NULL || slash[1] == '\0')
      return NULL;

   shell_region_t *r = shell_find_region(sh, name, slash - name + 1);
   if (r == NULL) {
      while (slash > name && *--slash != '/')
         ;

      if ((r = shell_find_region(sh, name, slash - name + 1)) == NULL)
         return NULL;
   }

   shell_scan_region(sh, r);
   return hash_get(sh->namemap, id);
}

static shell_object_t *shell_find_object(tcl_shell_t *sh, const char *name)
{
   shell_object_t *obj = shell_find_exact(sh, name);
   if (obj != NULL || *name == '\0')
      return obj;

   const size_t len = strlen(name);
   obj = shell_lookup(sh, name, len);

   shell_object_t *inner = shell_find_inner(sh, name, len, 0);
   if (obj == NULL || inner == NULL)
      return obj ?: inner;

   // Prefer the same spelling over a name in the component instance that
   // differs in case
   const char *slash = strrchr(name, '/');
   return inner->name == ident_new(slash + 1) ? inner : obj;
}

static shell_object_t *shell_find_longest(tcl_shell_t *sh, const char *name,
                                          const char **suffix)
{
   // Find the object with the longest name and return the indexes and
   // record fields that follow it
   size_t len = strlen(name);
   *suffix = name + len;

   shell_object_t *obj = shell_find_object(sh, name);
   while (obj == NULL) {
      do {
         if (len == 0 || name[--len] == '/')
            return NULL;
      } while (name[len] != '(' && name[len] != '[' && name[len] != '.');

      char *base LOCAL = xstrndup(name, len);
      obj = shell_find_object(sh, base);
      *suffix = name + len;
   }

   return obj;
}

static shell_object_t *shell_find_element(tcl_shell_t *sh, const char *name,
                                          const char **suffix)
{
   shell_object_t *obj = shell_find_longest(sh, name, suffix);
   if (obj != NULL || *name == '\0')
      return obj;

   // Paths begin below the top level: accept also a name without the first
   // slash and one with the name of the top level in front
   char *path LOCAL = xasprintf("%s%s", *name == '/' ? "" : "/", name);
   const char *rest;
   if (*name != '/' && (obj = shell_find_longest(sh, path, &rest)) != NULL)
      ;
   else {
      const char *below = shell_below_top(sh, path);
      if (below == NULL)
         return NULL;
      else if (below[1] == '\0')
         return &(sh->regions->obj);

      if ((obj = shell_find_longest(sh, below, &rest)) == NULL)
         return NULL;
   }

   *suffix = name + strlen(name) - strlen(rest);
   return obj;
}

static shell_value_t *shell_get_value(tcl_shell_t *sh, const char *name,
                                      const char **suffix)
{
   // Object that is not a signal and the element of it that is selected
   shell_object_t *obj = shell_find_element(sh, name, suffix);
   if (obj == NULL || obj->kind != SHELL_VALUE)
      return NULL;

   return container_of(obj, shell_value_t, obj);
}

static const void *shell_value_data(const shell_value_t *sv)
{
   mptr_t ptr = sv->proc != NULL ? sv->proc->privdata : sv->scope->privdata;
   if (sv->offset < 0 || ptr == MPTR_INVALID)
      return NULL;

   const void *context = *mptr_get(ptr);
   return context != NULL ? context + sv->offset : NULL;
}

static bool shell_select(tcl_shell_t *sh, const char *name,
                         const char *suffix, type_t *type, const void **ptr)
{
   // Follow the indexes and record fields after the name of a variable
   while (*suffix != '\0') {
      const int plen = suffix - name;
      if (*type == NULL || *ptr == NULL || !shell_has_layout(*type)) {
         tcl_error(sh, "cannot select an element of '%.*s'", plen, name);
         return false;
      }
      else if (*suffix == '.') {
         LOCAL_TEXT_BUF tb = tb_new();
         suffix = shell_simple_name(suffix + 1, tb);
         tree_t field = NULL;
         const int nfields = type_is_record(*type) ? type_fields(*type) : 0;
         int pos = 0;
         for (; pos < nfields; pos++) {
            tree_t f = type_field(*type, pos);
            if (strcasecmp(istr(tree_ident(f)), tb_get(tb)) == 0) {
               field = f;
               break;
            }
         }

         if (field == NULL) {
            tcl_error(sh, "'%.*s' has no field '%s'", plen, name,
                      tb_get(tb));
            return false;
         }

         *ptr += layout_of(*type)->parts[pos].offset;
         *type = tree_type(field);
         continue;
      }

      const char close = *suffix == '(' ? ')' : ']';
      char *eptr;
      const long long index = strtoll(suffix + 1, &eptr, 10);
      if (eptr == suffix + 1 || *eptr != close) {
         tcl_error(sh, "invalid index in '%s'", name);
         return false;
      }

      const void *data;
      const ffi_dim_t *dims;
      int64_t length, left;
      bool up;
      if (!type_is_array(*type) || !type_const_bounds(type_elem(*type))
          || !shell_array_data(*type, *ptr, &data, &dims, &length)
          || (dims == NULL && !shell_array_bounds(*type, NULL, 0, &left, &up,
                                                  &length))) {
         tcl_error(sh, "cannot index '%.*s'", plen, name);
         return false;
      }
      else if (dims != NULL) {
         left = dims[0].left;
         up = ffi_array_dir(dims[0].length) == RANGE_TO;
      }

      const int64_t pos = up ? index - left : left - index;
      if (pos < 0 || pos >= length) {
         tcl_error(sh, "index %lld is out of range for '%.*s'", index, plen,
                   name);
         return false;
      }

      *type = type_elem(*type);
      *ptr = data + pos * layout_of(*type)->size;
      suffix = eptr + 1;
   }

   return true;
}

static bool shell_vlog_is_twostate(vlog_node_t dt)
{
   // Same as in the code generator
   switch (vlog_kind(dt)) {
   case V_ENUM_DECL:
      return shell_vlog_is_twostate(vlog_get_type(vlog_type(dt)));
   case V_STRUCT_DECL:
   case V_UNION_DECL:
      {
         const int ndecls = vlog_decls(dt);
         for (int i = 0; i < ndecls; i++) {
            vlog_node_t t = vlog_get_type(vlog_type(vlog_decl(dt, i)));
            if (!shell_vlog_is_twostate(t))
               return false;
         }

         return ndecls > 0;
      }
   case V_DATA_TYPE:
      switch (vlog_subkind(dt)) {
      case DT_BIT:
      case DT_BYTE:
      case DT_SHORTINT:
      case DT_INT:
      case DT_LONGINT:
         return true;
      default:
         return false;
      }
   default:
      return false;
   }
}

static bool shell_vlog_is_integer(vlog_node_t v)
{
   vlog_node_t dt = vlog_get_type(vlog_type(v));
   if (dt == NULL || vlog_kind(dt) != V_DATA_TYPE)
      return false;

   switch (vlog_subkind(dt)) {
   case DT_INTEGER:
   case DT_BYTE:
   case DT_SHORTINT:
   case DT_INT:
   case DT_LONGINT:
   case DT_TIME:
      return true;
   default:
      return false;
   }
}

static bool shell_print_param(vlog_node_t v, vlog_node_t value,
                              const shell_format_t *fmt, text_buf_t *tb)
{
   switch (vlog_kind(value)) {
   case V_REF:
      {
         vlog_node_t d = vlog_ref(value);
         switch (vlog_kind(d)) {
         case V_LOCALPARAM:
         case V_ENUM_NAME:
            return vlog_has_value(d)
               && shell_print_param(v, vlog_value(d), fmt, tb);
         default:
            return false;
         }
      }
   case V_REAL:
      tb_printf(tb, "%.*g", DBL_DIG, vlog_dval(value));
      return true;
   case V_STRING:
      {
         number_t n = vlog_number(value);
         tb_append(tb, '"');
         for (int i = number_width(n) / 8 - 1; i >= 0; i--)
            tb_append(tb, number_byte(n, i));
         tb_append(tb, '"');
         return true;
      }
   case V_NUMBER:
      break;
   default:
      return false;
   }

   number_t n = vlog_number(value);
   const print_flags_t radix = fmt->flags & PRINT_F_RADIX;
   const bool defined = number_is_defined(n) && number_width(n) <= 64;

   if (defined && radix == PRINT_F_HEX)
      tb_printf(tb, "0x%"PRIx64, (uint64_t)number_integer(n));
   else if (defined && radix != PRINT_F_BIN && shell_vlog_is_integer(v))
      tb_printf(tb, "%"PRIi64, number_integer(n));
   else {
      // Extended or truncated to the declared width
      const int have = number_width(n), width = vlog_width(v) ?: have;
      const bool issigned = number_signed(n);
      for (int i = width - 1; i >= 0; i--) {
         vlog_logic_t bit = LOGIC_0;
         if (i < have)
            bit = number_bit(n, i);
         else if (issigned && have > 0)
            bit = number_bit(n, have - 1);
         tb_append(tb, "01zx"[bit]);
         if (shell_cut_value(fmt, tb))
            break;
      }
   }

   return true;
}

static bool shell_print_element(tcl_shell_t *sh, vlog_node_t type,
                                const uint64_t *ptr, bool fourstate,
                                const shell_format_t *fmt, text_buf_t *tb);

static vlog_node_t shell_simple_struct(vlog_node_t type)
{
   // Declaration of an unpacked structure without members which are arrays
   // or NULL for another type

   vlog_node_t decl = vlog_get_type(type);
   if (decl == NULL || vlog_kind(decl) != V_STRUCT_DECL
       || (vlog_flags(decl) & VLOG_F_PACKED))
      return NULL;

   const int ndecls = vlog_decls(decl);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(decl, i);
      if (vlog_is_array(d) || vlog_has_handles(d))
         return NULL;
   }

   return ndecls > 0 ? decl : NULL;
}

static bool shell_print_struct(tcl_shell_t *sh, vlog_node_t type,
                               const uint64_t *ptr, bool fourstate,
                               const shell_format_t *fmt, text_buf_t *tb)
{
   // Members of a structure which is an element of a dynamic array

   const unsigned size = vlog_size(type);
   const uint64_t *planes[2] = { ptr, fourstate ? ptr + 1 : NULL };
   if (size > 64) {
      planes[0] = (const uint64_t *)(uintptr_t)ptr[0];
      planes[1] = fourstate ? (const uint64_t *)(uintptr_t)ptr[1] : NULL;
   }

   tb_cat(tb, "'{");

   const int ndecls = vlog_decls(type);
   for (int i = 0; i < ndecls; i++) {
      vlog_node_t d = vlog_decl(type, i);
      const unsigned width = vlog_size(vlog_type(d));
      const unsigned offset = size - vlog_member_offset(type, d) - width;
      const int nwords = (width + 63) / 64;

      uint64_t *bits LOCAL = xcalloc_array(nwords * 2, sizeof(uint64_t));
      for (int j = 0; j < 2; j++) {
         for (unsigned k = 0; planes[j] != NULL && k < width; k++) {
            const unsigned pos = offset + k;
            const uint64_t bit = (planes[j][pos / 64] >> (pos % 64)) & 1;
            bits[j * nwords + k / 64] |= bit << (k % 64);
         }
      }

      if (i > 0)
         tb_append(tb, ',');

      tb_printf(tb, "%s:", istr(vlog_ident(d)));

      const uint64_t wide[2] = { (uintptr_t)bits, (uintptr_t)(bits + nwords) };
      if (!shell_print_element(sh, vlog_type(d), width > 64 ? wide : bits,
                               fourstate, fmt, tb))
         return false;
   }

   tb_append(tb, '}');
   return true;
}

static bool shell_print_element(tcl_shell_t *sh, vlog_node_t type,
                                const uint64_t *ptr, bool fourstate,
                                const shell_format_t *fmt, text_buf_t *tb)
{
   // Element of a dynamic array

   if (vlog_is_string(type)) {
      size_t len;
      const char *str = vstring_get(*ptr, &len);
      tb_append(tb, '"');
      tb_catn(tb, str, len);
      tb_append(tb, '"');
      return true;
   }
   else if (vlog_is_real(type)) {
      print_func_t *fn = printer_for(sh->printer, std_type(NULL, STD_REAL));
      tb_cat(tb, print_raw(fn, ptr, sizeof(double), 0));
      return true;
   }
   else if (vlog_is_array(type) || vlog_has_handles(type))
      return false;

   vlog_node_t st = shell_simple_struct(type);
   if (st != NULL)
      return shell_print_struct(sh, st, ptr, fourstate, fmt, tb);

   const unsigned width = vlog_size(type);
   const print_flags_t radix = fmt->flags & PRINT_F_RADIX;

   if (width <= 64 && radix != PRINT_F_BIN
       && (!fourstate || ptr[1] == 0)) {
      if (radix == PRINT_F_HEX)
         tb_printf(tb, "0x%"PRIx64, ptr[0]);
      else if (vlog_is_signed(type) && ((ptr[0] >> (width - 1)) & 1))
         tb_printf(tb, "%"PRIi64,
                   (int64_t)(ptr[0] | ~(UINT64_MAX >> (64 - width))));
      else
         tb_printf(tb, "%"PRIu64, ptr[0]);

      return true;
   }

   const uint64_t *planes[2] = { ptr, fourstate ? ptr + 1 : NULL };
   if (width > 64) {
      for (int i = 0; i < 2; i++) {
         if (planes[i] != NULL)
            planes[i] = (const uint64_t *)(uintptr_t)*planes[i];
      }
   }

   for (int i = width - 1; i >= 0; i--) {
      int bit = 0;
      for (int j = 0; j < 2; j++) {
         if (planes[j] != NULL)
            bit |= ((planes[j][i / 64] >> (i % 64)) & 1) << j;
      }

      tb_append(tb, "01zx"[bit]);
   }

   return true;
}

static bool shell_print_array(tcl_shell_t *sh, vlog_shape_t shape,
                              const void *ptr, bool fourstate,
                              const shell_format_t *fmt, text_buf_t *tb);

static bool shell_print_assoc(tcl_shell_t *sh, vlog_shape_t elem,
                              const varray_t *a, const shell_format_t *fmt,
                              text_buf_t *tb)
{
   uint64_t key;
   char *ptr;
   bool first = true;

   tb_cat(tb, "'{");
   for (assoc_iter_t it = {}; vassoc_next(a->assoc->map, &it, &key, &ptr);
        first = false) {
      if (!first)
         tb_append(tb, ',');

      if (shell_cut_value(fmt, tb))
         return true;

      varray_format_key(a, key, tb);
      tb_append(tb, ':');

      if (!shell_print_array(sh, elem, ptr, a->layout & ARRAY_FOUR_STATE,
                             fmt, tb))
         return false;
   }
   tb_append(tb, '}');
   return true;
}

static bool shell_print_array(tcl_shell_t *sh, vlog_shape_t shape,
                              const void *ptr, bool fourstate,
                              const shell_format_t *fmt, text_buf_t *tb)
{
   // Dynamic arrays and queues are not stored in signals

   if (vlog_shape_unpacked(shape) == 0)
      return shell_print_element(sh, vlog_shape_leaf(shape), ptr, fourstate,
                                 fmt, tb);

   vlog_node_t dim = vlog_shape_dim(shape, 0);
   const vlog_shape_t elem = vlog_shape_elem(shape);

   int64_t count;
   size_t stride;
   if (vlog_is_dynamic_dim(dim)) {
      const varray_t *a = *(const varray_t **)ptr;
      if (a == NULL)
         count = stride = 0;
      else if (a->assoc != NULL)
         return shell_print_assoc(sh, elem, a, fmt, tb);
      else {
         fourstate = !!(a->layout & ARRAY_FOUR_STATE);
         count  = a->count;
         stride = ARRAY_SCALARS(a->layout) * (fourstate ? 16 : 8);
         ptr    = a->data;
      }
   }
   else {
      count  = vlog_size(dim);
      stride = fourstate ? 16 : 8;

      const int nunpacked = vlog_shape_unpacked(elem);
      for (int i = 0; i < nunpacked; i++) {
         vlog_node_t next = vlog_shape_dim(elem, i);
         if (vlog_is_dynamic_dim(next))
            break;

         stride *= vlog_size(next);
      }
   }

   tb_cat(tb, "'{");
   for (int64_t i = 0; i < count; i++) {
      if (i > 0)
         tb_append(tb, ',');

      if (shell_cut_value(fmt, tb))
         return true;
      else if (!shell_print_array(sh, elem, ptr + i * stride, fourstate,
                                  fmt, tb))
         return false;
   }
   tb_append(tb, '}');
   return true;
}

static bool shell_print_value(tcl_shell_t *sh, const shell_value_t *sv,
                              type_t type, const void *ptr,
                              const shell_format_t *fmt, text_buf_t *tb)
{
   if (type != NULL)
      return ptr != NULL && shell_format_value(sh, type, ptr, fmt, tb);
   else if (sv->kind != KIND_VARIABLE)
      return shell_print_param(sv->vlog, vlog_value(sv->vlog), fmt, tb);
   else if (ptr != NULL && vlog_has_dynamic_dims(sv->vlog))
      return shell_print_array(sh, vlog_shape_of(sv->vlog), ptr, false,
                               fmt, tb);
   else if (ptr == NULL || vlog_is_handle_object(sv->vlog)
            || vlog_size(sv->vlog) != 1)
      return false;

   vlog_node_t dt = vlog_get_type(vlog_type(sv->vlog));
   if (dt == NULL)
      return false;
   else if (vlog_kind(dt) == V_DATA_TYPE && vlog_subkind(dt) == DT_REAL) {
      print_func_t *fn = printer_for(sh->printer, std_type(NULL, STD_REAL));
      tb_cat(tb, print_raw(fn, ptr, sizeof(double), 0));
      return true;
   }

   else if (vlog_is_string(dt)) {
      size_t len;
      const char *str = vstring_get(*(const uint64_t *)ptr, &len);
      tb_catn(tb, str, len);
      return true;
   }

   // Longer vectors are not stored in the frame
   const unsigned width = vlog_size(dt);
   if (width == 0 || width > 64)
      return false;

   const uint64_t abits = *(const uint64_t *)ptr;
   uint64_t bbits = 0;
   if (!shell_vlog_is_twostate(dt))
      bbits = ((const uint64_t *)ptr)[1];

   for (int i = width - 1; i >= 0; i--)
      tb_append(tb, "01zx"[((abits >> i) & 1) | ((bbits >> i) & 1) << 1]);

   return true;
}

static bool shell_cond_value(tcl_shell_t *sh, const char *name,
                             const shell_value_t *sv, type_t type,
                             const void *ptr, cond_object_t *obj)
{
   *obj = (cond_object_t){ .type = type, .ptr = ptr, .width = 1 };

   if (type != NULL) {
      if (ptr == NULL) {
         tcl_error(sh, "the value of '%s' is not known", name);
         return false;
      }
      else if (type_is_array(type) && shell_has_layout(type)) {
         const void *data;
         const ffi_dim_t *dims;
         int64_t length;
         if (dimension_of(type) == 1 && type_const_bounds(type_elem(type))
             && shell_array_data(type, ptr, &data, &dims, &length)) {
            obj->width = length;
            obj->size = layout_of(type_elem(type))->size;
            obj->indirect = dims != NULL;
         }
      }
      else if (!type_is_array(type) && shell_has_layout(type))
         obj->size = layout_of(type)->size;

      return true;   // Other types are refused by cond_bind
   }

   vlog_node_t v = sv->vlog;
   obj->vtype = vlog_get_type(vlog_type(v));

   if (sv->kind != KIND_VARIABLE) {
      LOCAL_TEXT_BUF tb = tb_new();
      const shell_format_t fmt = { .flags = PRINT_F_BIN };
      vlog_node_t value = vlog_value(v);
      if (vlog_kind(value) == V_REAL) {
         obj->storage = COND_REAL;
         obj->real = vlog_dval(value);
         return true;
      }
      else if (shell_print_param(v, value, &fmt, tb)
               && strspn(tb_get(tb), "01xz") == tb_len(tb)) {
         obj->storage = COND_DIGITS;
         obj->digits = tb_claim(tb);
         return true;
      }
   }
   else if (ptr != NULL && obj->vtype != NULL && !vlog_is_handle_object(v)
            && vlog_size(v) == 1) {
      vlog_node_t dt = obj->vtype;
      if (vlog_kind(dt) == V_DATA_TYPE && vlog_subkind(dt) == DT_REAL) {
         obj->type = std_type(NULL, STD_REAL);
         obj->size = sizeof(double);
         return true;
      }

      obj->width = vlog_size(dt);
      obj->storage =
         shell_vlog_is_twostate(dt) ? COND_TWOSTATE : COND_FOURSTATE;
      if (obj->width > 0 && obj->width <= 64)
         return true;
   }

   tcl_error(sh, "cannot use '%s' in a condition", name);
   return false;
}

static bool shell_cond_signal(tcl_shell_t *sh, const char *name,
                              cond_object_t *obj)
{
   shell_target_t t;
   if (!shell_get_target(sh, name, &t))
      return false;

   if (t.isreal || t.isstring) {
      tcl_error(sh, "cannot use '%s' in a condition", name);
      return false;
   }

   rt_signal_t *s = t.ss->signal;
   *obj = (cond_object_t){
      .type   = t.type,
      .size   = signal_size(s),
      .ptr    = signal_value(s) + t.offset * signal_size(s),
      .width  = t.width,
      .signal = s,
      .offset = t.offset,
   };

   if (t.type == NULL && tree_kind(t.ss->where) == T_VERILOG)
      obj->vtype = vlog_get_type(vlog_type(tree_vlog(t.ss->where)));

   return true;
}

static const char describe_help[] =
   "Return information about an object or region\n"
   "\n"
   "Syntax:\n"
   "  describe [options] <name>...\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "  -location\tAdd the source location of the declaration.\n"
   "\n"
   "Examples:\n"
   "  describe /uut/foo\n"
   "  describe /uut\n";

static const char *shell_mode_str(const shell_signal_t *ss)
{
   if (ss->vport != NULL) {
      switch (vlog_subkind(ss->vport)) {
      case V_PORT_INPUT:  return "in";
      case V_PORT_OUTPUT: return "out";
      case V_PORT_INOUT:  return "inout";
      default:            return "internal";
      }
   }
   else if (ss->port == NULL)
      return "internal";

   switch (tree_subkind(ss->port)) {
   case PORT_IN:      return "in";
   case PORT_OUT:     return "out";
   case PORT_INOUT:   return "inout";
   case PORT_BUFFER:  return "buffer";
   case PORT_LINKAGE: return "linkage";
   default:           return NULL;   // Mode view
   }
}

static void shell_vlog_dims(vlog_node_t v, text_buf_t *tb)
{
   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++) {
      int64_t left, right;
      vlog_node_t r = vlog_range(v, i);
      if (vlog_kind(r) == V_DIMENSION && vlog_subkind(r) == V_DIM_UNSIZED)
         tb_cat(tb, " []");
      else if (vlog_kind(r) == V_DIMENSION && vlog_subkind(r) == V_DIM_QUEUE)
         tb_cat(tb, " [$]");
      else if (vlog_kind(r) == V_DIMENSION && vlog_is_assoc_dim(r)) {
         tb_append(tb, ' ');
         vlog_dimension_name(r, tb);
      }
      else if (vlog_bounds(r, &left, &right))
         tb_printf(tb, " [%"PRIi64":%"PRIi64"]", left, right);
      else
         tb_cat(tb, " [?]");
   }
}

static void shell_vlog_type_name(vlog_node_t v, text_buf_t *tb)
{
   // Verilog nets and variables have no VHDL type: give the keyword
   // and the bounds as in the declaration
   if (vlog_kind(v) == V_NET_DECL) {
      switch (vlog_subkind(v)) {
      case V_NET_UWIRE:   tb_cat(tb, "uwire"); break;
      case V_NET_SUPPLY0: tb_cat(tb, "supply0"); break;
      case V_NET_SUPPLY1: tb_cat(tb, "supply1"); break;
      case V_NET_TRI:     tb_cat(tb, "tri"); break;
      case V_NET_TRIAND:  tb_cat(tb, "triand"); break;
      case V_NET_TRIOR:   tb_cat(tb, "trior"); break;
      case V_NET_TRIREG:  tb_cat(tb, "trireg"); break;
      case V_NET_TRI0:    tb_cat(tb, "tri0"); break;
      case V_NET_TRI1:    tb_cat(tb, "tri1"); break;
      case V_NET_WAND:    tb_cat(tb, "wand"); break;
      case V_NET_WOR:     tb_cat(tb, "wor"); break;
      default:            tb_cat(tb, "wire"); break;
      }
   }

   vlog_node_t dt = NULL;
   switch (vlog_kind(v)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_LOCALPARAM:
      dt = vlog_get_type(vlog_type(v));
      break;
   default:
      break;
   }

   if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE) {
      const char *what = NULL;
      bool vector = false;
      switch (vlog_subkind(dt)) {
      case DT_LOGIC:     what = "logic"; vector = true; break;
      case DT_BIT:       what = "bit"; vector = true; break;
      case DT_INTEGER:   what = "integer"; break;
      case DT_REAL:      what = "real"; break;
      case DT_BYTE:      what = "byte"; break;
      case DT_SHORTINT:  what = "shortint"; break;
      case DT_INT:       what = "int"; break;
      case DT_LONGINT:   what = "longint"; break;
      case DT_TIME:      what = "time"; break;
      case DT_SHORTREAL: what = "shortreal"; break;
      case DT_REALTIME:  what = "realtime"; break;
      case DT_EVENT:     what = "event"; break;
      case DT_STRING:    what = "string"; break;
      case DT_CHANDLE:   what = "chandle"; break;
      default:
         what = tb_len(tb) == 0 ? "logic" : NULL;
         vector = true;
         break;
      }

      if (what != NULL) {
         if (tb_len(tb) > 0)
            tb_append(tb, ' ');
         tb_cat(tb, what);
      }

      if (vector)
         shell_vlog_dims(dt, tb);
   }
   else if (dt != NULL) {
      const char *what = NULL;
      switch (vlog_kind(dt)) {
      case V_ENUM_DECL:   what = "enum"; break;
      case V_STRUCT_DECL: what = "struct"; break;
      case V_UNION_DECL:  what = "union"; break;
      default: break;
      }

      if (what != NULL) {
         if (tb_len(tb) > 0)
            tb_append(tb, ' ');
         tb_cat(tb, what);
      }
   }

   switch (vlog_kind(v)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_LOCALPARAM:
      shell_vlog_dims(v, tb);
      break;
   default:
      break;
   }
}

static Tcl_Obj *shell_type_name(const shell_object_t *obj)
{
   vlog_node_t v = NULL;
   type_t type = NULL;
   if (obj->kind == SHELL_VALUE) {
      const shell_value_t *sv = container_of(obj, shell_value_t, obj);
      if (sv->decl != NULL)
         type = tree_type(sv->decl);
      else
         v = sv->vlog;
   }
   else {
      const shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
      if (tree_kind(ss->where) == T_VERILOG)
         v = tree_vlog(ss->where);
      else
         type = tree_type(ss->where);
   }

   if (type != NULL)
      return Tcl_NewStringObj(type_pp(type), -1);

   LOCAL_TEXT_BUF tb = tb_new();
   shell_vlog_type_name(v, tb);
   return Tcl_NewStringObj(tb_get(tb), tb_len(tb));
}

static void shell_put_range(text_buf_t *tb, type_t index, int64_t left,
                            int64_t right, bool up)
{
   type_t base = type_base_recur(index);
   const bool isenum = type_is_enum(base);
   const char *dir = up ? "to" : "downto";

   tb_cat(tb, tb_len(tb) > 0 ? ",\"" : "\"");
   if (isenum && left >= 0 && left < type_enum_literals(base)
       && right >= 0 && right < type_enum_literals(base))
      tb_printf(tb, "%s %s %s",
                istr(ident_downcase(tree_ident(type_enum_literal(base, left)))),
                dir,
                istr(ident_downcase(tree_ident(type_enum_literal(base,
                                                                 right)))));
   else
      tb_printf(tb, "%"PRIi64" %s %"PRIi64, left, dir, right);
   tb_append(tb, '"');
}

static bool shell_type_ranges(type_t type, const ffi_dim_t *dims,
                              text_buf_t *tb)
{
   for (int nth = 0; type_is_array(type); type = type_elem(type)) {
      const int ndims = dimension_of(type);
      for (int i = 0; i < ndims; i++, nth++) {
         type_t index = index_type_of(type, i);
         tree_t r = type_is_unconstrained(type) ? NULL : range_of(type, i);
         int64_t low, high;
         if (r != NULL && folded_bounds(r, &low, &high)) {
            const bool up = tree_subkind(r) == RANGE_TO;
            shell_put_range(tb, index, up ? low : high, up ? high : low, up);
         }
         else if (dims != NULL) {
            const ffi_dim_t *d = &(dims[nth]);
            shell_put_range(tb, index, d->left,
                            ffi_array_right(d->left, d->length),
                            ffi_array_dir(d->length) == RANGE_TO);
         }
         else
            return false;
      }
   }

   return tb_len(tb) > 0;
}

static bool shell_vlog_ranges(vlog_node_t v, text_buf_t *tb)
{
   const int nranges = vlog_ranges(v);
   for (int i = 0; i < nranges; i++) {
      int64_t left, right;
      vlog_node_t r = vlog_range(v, i);
      if ((vlog_kind(r) == V_DIMENSION && vlog_is_dynamic_dim(r))
          || !vlog_bounds(r, &left, &right))
         return false;

      tb_cat(tb, tb_len(tb) > 0 ? ",\"" : "\"");
      tb_printf(tb, "%"PRIi64":%"PRIi64"\"", left, right);
   }

   return true;
}

static bool shell_object_ranges(tcl_shell_t *sh, shell_object_t *obj,
                                text_buf_t *tb)
{
   // Bounds of all dimensions of an array
   type_t type = NULL;
   const ffi_dim_t *dims = NULL;
   vlog_node_t v = NULL;

   if (obj->kind == SHELL_VALUE) {
      shell_value_t *sv = container_of(obj, shell_value_t, obj);
      if (sv->decl != NULL) {
         type = tree_type(sv->decl);

         const void *ptr = shell_value_data(sv), *data;
         int64_t length;
         if (ptr != NULL && type_is_array(type) && shell_has_layout(type)
             && !shell_array_data(type, ptr, &data, &dims, &length))
            dims = NULL;
      }
      else
         v = sv->vlog;
   }
   else {
      shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
      if (tree_kind(ss->where) == T_VERILOG)
         v = tree_vlog(ss->where);
      else {
         type = tree_type(ss->where);
         dims = shell_signal_dims(sh, ss);
      }
   }

   if (type != NULL)
      return shell_type_ranges(type, dims, tb);

   switch (vlog_kind(v)) {
   case V_NET_DECL:
   case V_VAR_DECL:
   case V_LOCAL_DECL:
   case V_LOCALPARAM:
      break;
   default:
      return false;
   }

   if (!shell_vlog_ranges(v, tb))
      return false;

   vlog_node_t dt = vlog_get_type(vlog_type(v));
   if (dt != NULL && vlog_kind(dt) == V_DATA_TYPE
       && (vlog_subkind(dt) == DT_LOGIC || vlog_subkind(dt) == DT_BIT
           || vlog_subkind(dt) == DT_IMPLICIT)
       && !shell_vlog_ranges(dt, tb))
      return false;

   return tb_len(tb) > 0;
}

static void shell_json_object(tcl_shell_t *sh, shell_object_t *obj,
                              text_buf_t *tb)
{
   shell_value_t *sv = NULL;
   shell_signal_t *ss = NULL;
   if (obj->kind == SHELL_VALUE)
      sv = container_of(obj, shell_value_t, obj);
   else
      ss = container_of(obj, shell_signal_t, obj);

   tb_cat(tb, "{\"name\":");
   json_string(tb, istr(obj->name), ident_len(obj->name));
   json_key(tb, "path");
   json_string(tb, istr(obj->path), ident_len(obj->path));
   json_key(tb, "kind");
   tb_printf(tb, "\"%s\"", shell_kind_str(sv != NULL ? sv->kind : KIND_SIGNAL));

   const char *mode = ss != NULL ? shell_mode_str(ss) : NULL;
   if (mode != NULL)
      tb_printf(tb, ",\"mode\":\"%s\"", mode);

   Tcl_Obj *type = shell_type_name(obj);
   Tcl_Size len;
   const char *str = Tcl_GetStringFromObj(type, &len);
   json_key(tb, "type");
   json_string(tb, str, len);
   Tcl_DecrRefCount(type);

   if (ss != NULL)
      tb_printf(tb, ",\"width\":%u", shell_signal_width(sh, ss));

   LOCAL_TEXT_BUF ranges = tb_new();
   if (shell_object_ranges(sh, obj, ranges))
      tb_printf(tb, ",\"ranges\":[%s]", tb_get(ranges));

   if (sv != NULL && sv->proc != NULL) {
      const char *proc = shell_proc_name(sv->proc);
      json_key(tb, "process");
      json_string(tb, proc, strlen(proc));
   }
   else if (sv != NULL && sv->kind == KIND_VARIABLE)
      tb_cat(tb, ",\"shared\":true");
}

static void json_regions(tcl_shell_t *sh, const char *name, text_buf_t *tb)
{
   // Paths of the objects below an instance start with these if they are
   // not the path that was given
   shell_region_t *r = shell_named_region(sh, name);
   if (r == NULL)
      return;

   shell_region_t *inner = shell_inner_region(sh, r);
   const size_t len = ident_len(r->obj.path);
   if (inner != NULL || strncmp(istr(r->obj.path), name, strlen(name)) != 0) {
      json_key(tb, "region");
      json_string(tb, istr(r->obj.path), len);
   }

   if (inner != NULL) {
      json_key(tb, "block");
      json_string(tb, istr(inner->obj.path), ident_len(inner->obj.path));
   }

   // An instance inside that has the name of the block is at the same path
   // in waveforms
   shell_object_t *child = shell_find_inner(sh, istr(r->obj.path), len, 0);
   if (child != NULL && child->kind == SHELL_REGION) {
      json_key(tb, "child");
      json_string(tb, istr(child->path), ident_len(child->path));
   }
}

static int shell_find_objects(tcl_shell_t *sh, int objc,
                              Tcl_Obj *const objv[])
{
   shell_select_t sel = { .kinds = ~0, .fmt = { .limit = 1024 } };
   bool json = false, values = false;
   int pos = 2;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-value") == 0)
         values = true;
      else if (!shell_select_option(opt, &pos, objc, objv, &sel))
         return syntax_error(sh, objv);
   }

   if (pos + 1 != objc)
      return syntax_error(sh, objv);

   object_list_t list = AINIT;
   if (!shell_select_objects(sh, Tcl_GetString(objv[pos]), &sel, &list))
      return TCL_ERROR;

   LOCAL_TEXT_BUF value = tb_new();

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      if (values)
         json_now(sh, tb);
      json_regions(sh, Tcl_GetString(objv[pos]), tb);
      json_key(tb, "objects");
      tb_append(tb, '[');

      for (int i = 0; i < list.count; i++) {
         if (i > 0)
            tb_append(tb, ',');

         shell_json_object(sh, list.items[i], tb);

         if (values) {
            json_key(tb, "value");
            shell_json_value(sh, list.items[i], &sel.fmt, value, tb);
         }

         tb_append(tb, '}');
      }

      tb_append(tb, ']');
      ACLEAR(list);
      return json_reply(sh, tb);
   }

   Tcl_Obj *result = Tcl_NewListObj(0, NULL);
   for (int i = 0; i < list.count; i++) {
      Tcl_Obj *path = tcl_ident_string(list.items[i]->path);
      Tcl_ListObjAppendElement(sh->interp, result, path);

      if (values) {
         if (!shell_print_object(sh, list.items[i], &sel.fmt, value))
            tb_rewind(value);

         Tcl_Obj *str = Tcl_NewStringObj(tb_get(value), tb_len(value));
         Tcl_ListObjAppendElement(sh->interp, result, str);
      }
   }

   ACLEAR(list);
   Tcl_SetObjResult(sh->interp, result);
   return TCL_OK;
}

static int shell_cmd_describe(ClientData cd, Tcl_Interp *interp,
                              int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false, location = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-location") == 0)
         location = true;
      else
         goto usage;
   }

   if (pos == objc)
      goto usage;

   const int count = objc - pos;
   Tcl_Obj *single[1], **result = single;

   if (count > 1)
      result = xmalloc_array(count, sizeof(Tcl_Obj *));

   for (int i = 0; pos < objc; pos++, i++) {
      const char *name = Tcl_GetString(objv[pos]);
      shell_object_t *obj = get_object(sh, name);
      if (obj == NULL)
         return TCL_ERROR;

      Tcl_Obj *d = result[i] = Tcl_NewDictObj();

      tcl_dict_put(sh, d, "name", tcl_ident_string(obj->name));
      tcl_dict_put(sh, d, "path", tcl_ident_string(obj->path));

      switch (obj->kind) {
      case SHELL_SIGNAL:
         {
            tcl_dict_put(sh, d, "kind", Tcl_NewStringObj("signal", -1));

            shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
            tcl_dict_put(sh, d, "type", shell_type_name(obj));

            // Only in the JSON reply so the plain reply is unchanged
            const char *mode = shell_mode_str(ss);
            if (json && mode != NULL)
               tcl_dict_put(sh, d, "mode", Tcl_NewStringObj(mode, -1));
         }
         break;
      case SHELL_REGION:
         tcl_dict_put(sh, d, "kind", Tcl_NewStringObj("region", -1));
         break;
      case SHELL_VALUE:
         {
            shell_value_t *sv = container_of(obj, shell_value_t, obj);
            const char *kind = shell_kind_str(sv->kind);
            tcl_dict_put(sh, d, "kind", Tcl_NewStringObj(kind, -1));
            tcl_dict_put(sh, d, "type", shell_type_name(obj));
         }
         break;
      }

      if (location)
         shell_describe_location(sh, d, obj);
   }

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_key(tb, "objects");
      tb_append(tb, '[');
      for (int i = 0; i < count; i++) {
         if (i > 0)
            tb_append(tb, ',');
         json_dict(sh, tb, result[i]);
         Tcl_DecrRefCount(result[i]);
      }
      tb_append(tb, ']');

      if (count > 1)
         free(result);

      return json_reply(sh, tb);
   }

   if (count > 1) {
      Tcl_Obj *list = Tcl_NewListObj(count, result);
      Tcl_SetObjResult(interp, list);
      free(result);
   }
   else
      Tcl_SetObjResult(interp, result[0]);

   return TCL_OK;

 usage:
   return syntax_error(sh, objv);
}

static const char processes_help[] =
   "List the processes in the design and their state\n"
   "\n"
   "Syntax:\n"
   "  processes [options] [<pattern>]\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "The state of a process is one of:\n"
   "  ready\tScheduled to run in the current or next cycle.\n"
   "  delayed\tWaiting for a timeout to expire.\n"
   "  waiting\tWaiting for a signal event, or suspended indefinitely.\n"
   "\n"
   "Examples:\n"
   "  processes\n"
   "  processes /uut/*\n";

static const char *process_state(rt_proc_t *proc)
{
   if (proc->wakeable.pending)
      return "ready";
   else if (proc->wakeable.delayed)
      return "delayed";
   else
      return "waiting";
}

static int shell_cmd_processes(ClientData cd, Tcl_Interp *interp,
                               int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   const char *glob = "*";
   if (pos < objc)
      glob = Tcl_GetString(objv[pos++]);

   if (pos != objc)
      return syntax_error(sh, objv);

   LOCAL_TEXT_BUF tb = tb_new();
   LOCAL_TEXT_BUF path = tb_new();
   Tcl_Obj *list = Tcl_NewListObj(0, NULL);

   if (json) {
      json_begin(tb);
      json_key(tb, "processes");
      tb_append(tb, '[');
   }

   int count = 0;
   for (int i = 0; i < sh->nregions; i++) {
      rt_scope_t *scope = sh->regions[i].scope;

      for (int j = 0; j < scope->procs.count; j++) {
         rt_proc_t *proc = scope->procs.items[j];

         // The process name is its full hierarchical path
         const char *full = istr(ident_downcase(proc->name));
         const char *last = strrchr(full, ':');
         ident_t name = ident_new(last != NULL ? last + 1 : full);

         tb_rewind(path);
         tb_istr(path, sh->regions[i].obj.path);
         tb_istr(path, name);

         if (!ident_glob(ident_new(tb_get(path)), glob, -1))
            continue;

         const char *state = process_state(proc);
         const loc_t *loc = tree_loc(proc->where);
         const char *file = loc_file_str(loc);
         const unsigned line =
            loc->first_line == LINE_INVALID ? 0 : loc->first_line;

         if (json) {
            if (count > 0)
               tb_append(tb, ',');

            tb_cat(tb, "{\"name\":");
            json_string(tb, istr(name), ident_len(name));
            tb_cat(tb, ",\"path\":");
            json_string(tb, tb_get(path), tb_len(path));
            tb_printf(tb, ",\"state\":\"%s\",\"file\":", state);
            if (file != NULL)
               json_string(tb, file, strlen(file));
            else
               tb_cat(tb, "null");
            if (line > 0)
               tb_printf(tb, ",\"line\":%u}", line);
            else
               tb_cat(tb, ",\"line\":null}");
         }
         else {
            Tcl_Obj *d = Tcl_NewDictObj();
            tcl_dict_put(sh, d, "name", tcl_ident_string(name));
            tcl_dict_put(sh, d, "path",
                         Tcl_NewStringObj(tb_get(path), tb_len(path)));
            tcl_dict_put(sh, d, "state", Tcl_NewStringObj(state, -1));
            if (file != NULL)
               tcl_dict_put(sh, d, "file", Tcl_NewStringObj(file, -1));
            if (line > 0)
               tcl_dict_put(sh, d, "line", Tcl_NewIntObj(line));
            Tcl_ListObjAppendElement(interp, list, d);
         }

         count++;
      }
   }

   if (json) {
      Tcl_DecrRefCount(list);
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(interp, list);
   return TCL_OK;
}

static const char force_help[] =
   "Force the value of a signal\n"
   "\n"
   "Syntax:\n"
   "  force [options] <signal> <value> [<time>] [<value> <time>]...\n"
   "  force [-json]\n"
   "\n"
   "Options:\n"
   "  -repeat <time>\tStart the list of values again after this time.\n"
   "  -cancel <time>\tStop forcing the signal after this time.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "Value can be either an enumeration literal ('1', true), an integer "
   "(42, 0), or a bit string literal (\"10111\") and must be appropriate "
   "for the signal type. Without arguments lists all currently forced "
   "signals and the values that are still to come.\n"
   "\n"
   "A value without a time is forced at once.  Times count from the "
   "moment the command is given, must be in ascending order, and are "
   "written with a unit such as {5 ns}, 5ns or 2.5 us.  The repeat time "
   "must be longer than the last time in the list.  Another "
   "$bold$force$$ or $bold$noforce$$ of the same signal cancels all the "
   "values that have not been reached.\n"
   "\n"
   "A $bold$run$$ without a time ends when the only events left are the "
   "values of repeated lists and no process has reacted to them during a "
   "whole period.\n"
   "\n"
   "The signal may be an element of an array with one index in "
   "parentheses per level such as /uut/mem(5).  The value of a Verilog "
   "variable, net or memory word is a bit string such as 0101, X\"A5\" "
   "or 8'hA5.\n"
   "\n"
   "Examples:\n"
   "  force /uut/foo '1'\n"
   "  force /bitvec \"10011\"\n"
   "  force /uut/mem(5) X\"AB\"\n"
   "  force /uut/reset '1' 0 '0' {100 ns}\n"
   "  force /uut/clk '0' 0 '1' {5 ns} -repeat {10 ns}\n";

static void shell_format_time(text_buf_t *tb, uint64_t time)
{
   static const char *units[] = { "fs", "ps", "ns", "us", "ms" };

   int unit = 0;
   for (; time > 0 && time % 1000 == 0 && unit + 1 < ARRAY_LEN(units); unit++)
      time /= 1000;

   tb_printf(tb, "%"PRIu64" %s", time, units[unit]);
}

static bool shell_list_pending(tcl_shell_t *sh, const shell_target_t *t,
                               const rt_stimulus_t *st, bool forced,
                               bool json, text_buf_t *tb)
{
   // The values still to come, for a repeated list those of one period
   const unsigned npending = st->period > 0 ? st->count : st->count - st->next;
   const uint64_t cancel = st->start + st->cancel;

   if (json)
      tb_cat(tb, ",\"pending\":[");

   bool first = true;
   for (unsigned i = 0; i < npending; i++) {
      const unsigned pos = (st->next + i) % st->count;
      uint64_t when = st->base + st->times[pos];
      if (pos < st->next)
         when += st->period;

      if (st->cancel > 0 && when >= cancel)
         break;

      shell_target_t e = *t;
      e.offset = pos * t->width;

      const char *str = shell_format_target(sh, &e, st->values);
      if (str == NULL)
         return false;

      if (json) {
         tb_printf(tb, "%s{\"time\":%"PRIu64",\"value\":", first ? "" : ",",
                   when);
         json_string(tb, str, strlen(str));
         tb_append(tb, '}');
      }
      else {
         tb_printf(tb, "%s%s at ", first && !forced ? "" : ", ", str);
         shell_format_time(tb, when);
      }

      first = false;
   }

   if (json) {
      tb_append(tb, ']');
      if (st->period > 0)
         tb_printf(tb, ",\"repeat\":%"PRIu64, st->period);
      if (st->cancel > 0)
         tb_printf(tb, ",\"cancel\":%"PRIu64, cancel);
   }
   else {
      if (st->period > 0) {
         tb_cat(tb, ", repeat ");
         shell_format_time(tb, st->period);
      }
      if (st->cancel > 0) {
         tb_cat(tb, ", cancel at ");
         shell_format_time(tb, cancel);
      }
   }

   return true;
}

static int shell_assign_reply(tcl_shell_t *sh, const char *name,
                              const shell_target_t *t, bool timed)
{
   LOCAL_TEXT_BUF tb = tb_new();
   json_begin(tb);
   json_key(tb, "name");
   json_string(tb, name, strlen(name));
   tb_printf(tb, ",\"width\":%u", t->width);

   if (timed) {
      const rt_stimulus_t *st = sh->forces[sh->nforces - 1].stimulus;
      if (!shell_list_pending(sh, t, st, st->current >= 0, true, tb))
         return TCL_ERROR;
   }

   return json_reply(sh, tb);
}

static bool shell_list_force(tcl_shell_t *sh, const char *name,
                             const shell_target_t *t, const uint8_t *value,
                             text_buf_t *json)
{
   // The value is NULL if the signal is only forced at a later time
   const char *str = NULL;
   if (value != NULL && (str = shell_format_target(sh, t, value)) == NULL)
      return false;

   LOCAL_TEXT_BUF tb = tb_new();
   if (json != NULL) {
      tb_cat(tb, "{\"name\":");
      json_string(tb, name, strlen(name));
      tb_cat(tb, ",\"value\":");
      if (str != NULL)
         json_string(tb, str, strlen(str));
      else
         tb_cat(tb, "null");
   }
   else if (str != NULL)
      tb_cat(tb, str);

   for (unsigned i = 0; i < sh->nforces; i++) {
      shell_force_t *f = &(sh->forces[i]);
      if (f->stimulus == NULL || f->stimulus->signal != t->ss->signal
          || f->offset != t->offset || f->width != t->width)
         continue;

      if (!shell_list_pending(sh, t, f->stimulus, value != NULL,
                              json != NULL, tb))
         return false;

      f->listed = true;
      break;
   }

   if (json != NULL)
      tb_printf(json, "%s%s}", tb_get(json)[tb_len(json) - 1] == '[' ? "" : ",",
                tb_get(tb));
   else
      shell_printf(sh, "force %s %s\n", name, tb_get(tb));

   return true;
}

static bool shell_partly_pending(tcl_shell_t *sh, const shell_target_t *t)
{
   // True if there is a list of values for an element of the signal
   for (unsigned i = 0; i < sh->nforces; i++) {
      const shell_force_t *f = &(sh->forces[i]);
      if (f->stimulus != NULL && f->stimulus->signal == t->ss->signal
          && f->width < t->width && f->offset >= t->offset
          && f->offset < t->offset + t->width)
         return true;
   }

   return false;
}

static int shell_list_forces(tcl_shell_t *sh, bool json)
{
   shell_drop_released(sh);

   for (unsigned i = 0; i < sh->nforces; i++)
      sh->forces[i].listed = false;

   LOCAL_TEXT_BUF tb = tb_new();
   text_buf_t *out = json ? tb : NULL;
   json_begin(tb);
   json_key(tb, "forces");
   tb_append(tb, '[');

   for (int i = 0; i < sh->nsignals; i++) {
      shell_signal_t *ss = &(sh->signals[i]);
      rt_signal_t *s = ss->signal;
      if (!shell_is_forced(s, 0, signal_width(s), false))
         continue;

      shell_target_t t;
      if (!shell_get_target(sh, istr(ss->obj.path), &t))
         return TCL_ERROR;
      else if (!shell_is_forced(s, t.offset, t.width, false))
         continue;   // Another part of the same signal

      uint8_t *value LOCAL = xmalloc(s->shared.size);
      get_forcing_value(s, value);

      // Arrays forced in part or that cannot be printed as a whole are
      // listed by element
      tree_t where = shell_signal_decl(s);
      vlog_node_t v = tree_kind(where) == T_VERILOG ? tree_vlog(where) : NULL;
      const bool whole = shell_is_forced(s, t.offset, t.width, true)
         && !shell_partly_pending(sh, &t)
         && (t.type == NULL || printer_for(sh->printer, t.type) != NULL);
      int64_t left, length;
      bool up;
      if (!whole
          && shell_array_bounds(t.type, v, 0, &left, &up, &length)
          && length > 0) {
         shell_target_t e = t;
         e.width = t.width / length;
         e.type  = v == NULL ? type_elem(t.type) : t.type;

         for (int64_t j = 0; j < length; j++) {
            e.offset = t.offset + j * e.width;
            if (!shell_is_forced(s, e.offset, e.width, true))
               continue;

            char *name LOCAL =
               nvc_asprintf("%s(%"PRIi64")", istr(ss->obj.path),
                            up ? left + j : left - j);
            if (!shell_list_force(sh, name, &e, value, out))
               return TCL_ERROR;
         }
      }
      else if (!shell_list_force(sh, istr(ss->obj.path), &t, value, out))
         return TCL_ERROR;
   }

   // Signals that are not forced yet and elements of elements
   for (unsigned i = 0; i < sh->nforces; i++) {
      const shell_force_t *f = &(sh->forces[i]);
      if (f->stimulus == NULL || f->listed)
         continue;

      shell_target_t t;
      if (!shell_get_target(sh, f->name, &t))
         return TCL_ERROR;

      rt_signal_t *s = t.ss->signal;
      uint8_t *value LOCAL = xmalloc(s->shared.size);
      const bool forced = shell_is_forced(s, t.offset, t.width, true);
      if (forced)
         get_forcing_value(s, value);

      if (!shell_list_force(sh, f->name, &t, forced ? value : NULL, out))
         return TCL_ERROR;
   }

   if (json) {
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   return TCL_OK;
}

static int shell_cmd_force(ClientData cd, Tcl_Interp *interp,
                           int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false, timed = false;
   uint64_t period = 0, cancel = 0;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-repeat") == 0 || strcmp(opt, "-cancel") == 0) {
         pos--;   // Same as at the end
         break;
      }
      else
         return syntax_error(sh, objv);
   }

   if (pos == objc)
      return shell_list_forces(sh, json);

   const char *signame = NULL;
   uint64_t *times LOCAL = xcalloc_array(objc, sizeof(uint64_t));
   int *words LOCAL = xcalloc_array(objc, sizeof(int));
   unsigned count = 0;

   while (pos < objc) {
      const char *word = Tcl_GetString(objv[pos++]);
      const bool repeat = strcmp(word, "-repeat") == 0;
      if (repeat || strcmp(word, "-cancel") == 0) {
         if (pos == objc)
            return syntax_error(sh, objv);
         else if (!shell_parse_delay(sh, &pos, objc, objv,
                                     repeat ? &period : &cancel))
            return TCL_ERROR;
         else if (repeat && period == 0)
            return tcl_error(sh, "the repeat time must be longer than the "
                             "last time in the list");
         else if (!repeat && cancel == 0)
            return tcl_error(sh, "the cancel time must be after the first "
                             "time in the list");

         timed = true;
      }
      else if (signame == NULL)
         signame = word;
      else {
         words[count] = pos - 1;

         const char *next = pos < objc ? Tcl_GetString(objv[pos]) : NULL;
         if (next == NULL || strcmp(next, "-repeat") == 0
             || strcmp(next, "-cancel") == 0) {
            if (count > 0)
               return tcl_error(sh, "value '%s' has no time", word);
         }
         else if (!shell_parse_delay(sh, &pos, objc, objv, &(times[count])))
            return TCL_ERROR;

         if (count > 0 && times[count] <= times[count - 1])
            return tcl_error(sh, "the times of the values must be in "
                             "ascending order");

         timed |= times[count++] > 0;
      }
   }

   if (count == 0)
      return syntax_error(sh, objv);
   else if (period > 0 && period <= times[count - 1])
      return tcl_error(sh, "the repeat time must be longer than the last "
                       "time in the list");
   else if (cancel > 0 && cancel <= times[0])
      return tcl_error(sh, "the cancel time must be after the first time "
                       "in the list");
   else if (!shell_not_stopped(sh))
      return TCL_ERROR;

   shell_target_t t;
   if (!shell_get_target(sh, signame, &t))
      return TCL_ERROR;

   rt_signal_t *s = t.ss->signal;
   const size_t size = t.width * signal_size(s);
   uint8_t *values LOCAL = xmalloc(count * size);
   for (unsigned i = 0; i < count; i++) {
      const char *valstr = Tcl_GetString(objv[words[i]]);
      uint8_t *value LOCAL =
         shell_target_value(sh, &t, signame, valstr, "force");
      if (value == NULL)
         return TCL_ERROR;

      memcpy(values + i * size, value, size);
   }

   if (timed) {
      // The present value stays until the first time in the list
      shell_cancel_stimuli(sh, s, t.offset, t.width);
      if (times[0] == 0)
         shell_drop_forces(sh, s, t.offset, t.width);

      rt_stimulus_t *st = xcalloc(sizeof(rt_stimulus_t));
      st->signal = s;
      st->offset = t.offset;
      st->width  = t.width;
      st->mode   = shell_release_mode(s);
      st->count  = count;
      st->period = period;
      st->cancel = cancel;
      st->times  = times;
      st->values = values;

      times = NULL;
      values = NULL;

      shell_force_t *f =
         shell_new_force(sh, t.ss - sh->signals, t.offset, t.width);
      f->stimulus = st;
      f->name = xstrdup(signame);

      model_start_stimulus(sh->model, st);
   }
   else {
      model_force(sh->model, s, values, t.offset, t.width);
      shell_add_force(sh, &t, values);
   }

   shell_update_now(sh);

   if (json)
      return shell_assign_reply(sh, signame, &t, timed);

   return TCL_OK;
}

static const char noforce_help[] =
   "Stop forcing the value of signals\n"
   "\n"
   "Syntax:\n"
   "  noforce <signal>...\n"
   "  noforce *\n"
   "\n"
   "The second form stops forcing all currently forced signals.  Values "
   "given to $bold$force$$ for later times are cancelled.\n"
   "\n"
   "Examples:\n"
   "  noforce /uut/foo /baz\n";

static int shell_cmd_noforce(ClientData cd, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;
   else if (objc == 1)
      return syntax_error(sh, objv);
   else if (!shell_not_stopped(sh))
      return TCL_ERROR;

   for (int i = 1; i < objc; i++) {
      const char *signame = Tcl_GetString(objv[i]);
      if (strcmp(signame, "*") == 0) {
         for (int i = 0; i < sh->nsignals; i++) {
            rt_signal_t *s = sh->signals[i].signal;
            shell_release(sh, s, 0, signal_width(s));
         }

         while (sh->nforces > 0)
            shell_remove_force(sh, sh->nforces - 1);
      }
      else {
         shell_target_t t;
         if (!shell_get_target(sh, signame, &t))
            return TCL_ERROR;

         shell_drop_released(sh);

         const unsigned before = sh->nforces;
         shell_cancel_stimuli(sh, t.ss->signal, t.offset, t.width);

         if (!shell_is_forced(t.ss->signal, t.offset, t.width, false)) {
            if (sh->nforces < before)
               continue;   // Was only forced at a later time

            return tcl_error(sh, "signal %s is not forced", signame);
         }

         shell_release(sh, t.ss->signal, t.offset, t.width);
         shell_drop_forces(sh, t.ss->signal, t.offset, t.width);
      }
   }

   shell_update_now(sh);
   return TCL_OK;
}

static const char deposit_help[] =
   "Deposit a value on a signal\n"
   "\n"
   "Syntax:\n"
   "  deposit [options] <signal> <value>\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "The value becomes the driving value of the signal in the next delta "
   "cycle of the simulation and lasts until a driver of the signal "
   "changes it.  The signal and value are written as for $bold$force$$.\n"
   "\n"
   "Examples:\n"
   "  deposit /uut/count 5\n"
   "  deposit /uut/mem(3) X\"A5\"\n";

static int shell_cmd_deposit(ClientData cd, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   if (objc - pos != 2)
      return syntax_error(sh, objv);
   else if (!shell_not_stopped(sh))
      return TCL_ERROR;

   const char *signame = Tcl_GetString(objv[pos]);
   const char *valstr = Tcl_GetString(objv[pos + 1]);

   shell_target_t t;
   if (!shell_get_target(sh, signame, &t))
      return TCL_ERROR;

   uint8_t *value LOCAL =
      shell_target_value(sh, &t, signame, valstr, "deposit");
   if (value == NULL)
      return TCL_ERROR;

   model_deposit(sh->model, t.ss->signal, value, t.offset, t.width);
   shell_update_now(sh);

   if (json)
      return shell_assign_reply(sh, signame, &t, false);

   return TCL_OK;
}

static const char readmem_help[] =
   "Load the elements of an array signal from a memory file\n"
   "\n"
   "Syntax:\n"
   "  readmem [options] <file> <signal> [<start> [<end>]]\n"
   "\n"
   "Options:\n"
   "  -binary\tWords in the file are binary, default is hexadecimal.\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "The file has the format of the Verilog readmemh and readmemb system "
   "tasks: words separated by white space, // and /* */ comments, and "
   "@ followed by a hexadecimal index to continue loading from that "
   "index.  The first word goes to the lowest index or to <start>, the "
   "following ones towards the highest index or towards <end>.  Words "
   "are deposited as with $bold$deposit$$.  The elements of the array "
   "must be bit vectors, bits or integers, or the words of a Verilog "
   "memory.  Returns the number of words loaded.\n"
   "\n"
   "Examples:\n"
   "  readmem rom.hex /uut/rom\n"
   "  readmem -binary init.txt /uut/mem 16 31\n";

static bool shell_load_word(const char *word, size_t len, int radix,
                            type_t elem, const uint8_t map[4],
                            unsigned width, size_t valuesz, uint8_t *dst)
{
   if (elem != NULL && type_is_integer(elem)) {
      // Unsigned integer in the radix of the file
      uint64_t value = 0;
      bool any = false;
      for (size_t i = 0; i < len; i++) {
         const char c = word[i];
         int digit;
         if (c == '_')
            continue;
         else if (c >= '0' && c <= '9')
            digit = c - '0';
         else if (c >= 'a' && c <= 'f')
            digit = 10 + c - 'a';
         else if (c >= 'A' && c <= 'F')
            digit = 10 + c - 'A';
         else
            return false;

         if (digit >= radix || value > (UINT64_MAX - digit) / radix)
            return false;

         value = value * radix + digit;
         any = true;
      }

      int64_t low, high;
      range_bounds(range_of(elem, 0), &low, &high);
      if (!any || value > INT64_MAX || (int64_t)value < low
          || (int64_t)value > high)
         return false;

      const int64_t ival = value;
      memcpy(dst, &ival, valuesz);
      return true;
   }

   LOCAL_TEXT_BUF bits = tb_new();
   return shell_parse_digits(word, len, radix, bits)
      && shell_map_bits(bits, map, width, dst);
}

static int shell_cmd_readmem(ClientData cd, Tcl_Interp *interp,
                             int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   bool json = false;
   int radix = 16, pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-binary") == 0)
         radix = 2;
      else
         return syntax_error(sh, objv);
   }

   if (objc - pos < 2 || objc - pos > 4)
      return syntax_error(sh, objv);
   else if (!shell_not_stopped(sh))
      return TCL_ERROR;

   const char *fname = Tcl_GetString(objv[pos++]);
   const char *signame = Tcl_GetString(objv[pos++]);

   shell_target_t t;
   if (!shell_get_target(sh, signame, &t))
      return TCL_ERROR;

   rt_signal_t *s = t.ss->signal;
   vlog_node_t v = t.type == NULL ? tree_vlog(shell_signal_decl(s)) : NULL;

   int64_t left, length;
   bool up;
   if (v != NULL && (vlog_kind(v) != V_VAR_DECL || vlog_ranges(v) != 1
                     || t.width != signal_width(s)))
      return tcl_error(sh, "%s is not a Verilog memory variable with one "
                       "unpacked dimension", signame);
   else if (!shell_array_bounds(t.type, v, 0, &left, &up, &length)
            || length == 0)
      return tcl_error(sh, "%s is not an array", signame);

   const unsigned ew = t.width / length;
   const size_t valuesz = signal_size(s);
   type_t elem = v == NULL ? type_elem(t.type) : NULL;

   uint8_t map[4] = {};
   if (elem != NULL && type_is_integer(elem))
      ;
   else if ((elem != NULL && !type_is_character_array(elem)
             && !(type_is_enum(elem) && ew == 1))
            || !shell_bit_map(elem, map) || valuesz != 1)
      return tcl_error(sh, "cannot load the elements of %s from a memory "
                       "file", signame);

   const int64_t low = up ? left : left - length + 1;
   const int64_t high = low + length - 1;

   Tcl_WideInt start = low, end = high;
   if (pos < objc && Tcl_GetWideIntFromObj(interp, objv[pos++], &start))
      return TCL_ERROR;
   else if (pos < objc && Tcl_GetWideIntFromObj(interp, objv[pos++], &end))
      return TCL_ERROR;

   if (start < low || start > high || end < low || end > high)
      return tcl_error(sh, "range %"PRIi64" to %"PRIi64" is outside the "
                       "index range %"PRIi64" to %"PRIi64" of %s",
                       (int64_t)start, (int64_t)end, low, high, signame);

   FILE *f = fopen(fname, "rb");
   if (f == NULL)
      return tcl_error(sh, "cannot open %s: %s", fname, strerror(errno));

   LOCAL_TEXT_BUF tb = tb_new();
   char chunk[4096];
   size_t nread;
   while ((nread = fread(chunk, 1, sizeof(chunk), f)) > 0)
      tb_catn(tb, chunk, nread);
   fclose(f);

   // Parse the whole file before changing anything
   uint8_t *values LOCAL = xmalloc(s->shared.size);
   memcpy(values, signal_value(s), s->shared.size);
   bool *loaded LOCAL = xcalloc_array(length, sizeof(bool));

   const int64_t step = start <= end ? 1 : -1;
   const int64_t amin = MIN(start, end), amax = MAX(start, end);
   int64_t addr = start;
   unsigned nwords = 0, line = 1;

   for (const char *p = tb_get(tb); *p != '\0'; ) {
      if (*p == '\n') {
         line++;
         p++;
      }
      else if (isspace_iso88591(*p))
         p++;
      else if (p[0] == '/' && p[1] == '/') {
         while (*p != '\0' && *p != '\n')
            p++;
      }
      else if (p[0] == '/' && p[1] == '*') {
         for (p += 2; *p != '\0' && !(p[0] == '*' && p[1] == '/'); p++) {
            if (*p == '\n')
               line++;
         }

         if (*p == '\0')
            return tcl_error(sh, "%s:%u: unterminated comment", fname, line);

         p += 2;
      }
      else if (*p == '@') {
         char *eptr;
         addr = strtoll(p + 1, &eptr, 16);
         if (eptr == p + 1)
            return tcl_error(sh, "%s:%u: invalid address", fname, line);

         p = eptr;
      }
      else {
         const char *word = p;
         while (*p != '\0' && !isspace_iso88591(*p) && *p != '/')
            p++;

         if (addr < amin || addr > amax)
            return tcl_error(sh, "%s:%u: index %"PRIi64" is outside the "
                             "range %"PRIi64" to %"PRIi64, fname, line,
                             addr, amin, amax);

         const int64_t epos = up ? addr - left : left - addr;
         uint8_t *dst = values + (t.offset + epos * ew) * valuesz;
         if (!shell_load_word(word, p - word, radix, elem, map, ew,
                              valuesz, dst))
            return tcl_error(sh, "%s:%u: invalid word '%.*s' for %s",
                             fname, line, (int)(p - word), word, signame);

         loaded[epos] = true;
         nwords++;
         addr += step;
      }
   }

   // One deposit for each run of consecutive elements
   for (int64_t i = 0, j; i < length; i = j) {
      for (j = i; j < length && loaded[j]; j++)
         ;

      if (j > i)
         model_deposit(sh->model, s, values + (t.offset + i * ew) * valuesz,
                       t.offset + i * ew, (j - i) * ew);
      else
         j++;
   }

   shell_update_now(sh);

   if (json) {
      LOCAL_TEXT_BUF reply = tb_new();
      json_begin(reply);
      json_key(reply, "name");
      json_string(reply, signame, strlen(signame));
      tb_printf(reply, ",\"words\":%u", nwords);
      return json_reply(sh, reply);
   }

   Tcl_SetObjResult(interp, Tcl_NewIntObj(nwords));
   return TCL_OK;
}

static const char log_help[] =
   "Select the signals recorded in the waveform\n"
   "\n"
   "Syntax:\n"
   "  log [-r] [-json] [--] <pattern>...\n"
   "  log [-json]\n"
   "  log -status\n"
   "\n"
   "Records the matching signals from the present time on and returns the "
   "number of signals that match.  Without a pattern returns the names of the "
   "signals which are recorded.\n"
   "\n"
   "Options:\n"
   "  -r, -recursive\tInclude the regions below.\n"
   "  -status\tReturns all, none or some.\n"
   "  -json\t\tReply with a single line JSON object.\n"
   "\n"
   "In a pattern * and ? do not match the separator between two names.  The "
   "name of a region, record or array stands for the signals in it.  An alias "
   "is recorded together with the signal it stands for.\n"
   "\n"
   "The signals in an FST or VCD file must be selected before the first run.  "
   "The file contains every signal if this command is not used.\n"
   "\n"
   "Examples:\n"
   "  log -r /*\tRecord all signals in the design\n"
   "  log /uut\tRecord the signals of UUT\n"
   "  log /uut/x*\tAll signals in instance UUT that start with X\n";

static const char nolog_help[] =
   "Stop recording signals in the waveform\n"
   "\n"
   "Syntax:\n"
   "  nolog [-r] [-json] [--] <pattern>...\n"
   "\n"
   "Changes up to the present time are kept.  Options and patterns are the "
   "same as for log.\n";

typedef struct {
   const char *pattern;
   size_t      length;
   size_t      dir;        // Length without the last name
   bool        recursive;
   bit_mask_t *matched;    // One bit for each signal
} shell_glob_t;

static bool shell_glob_match(const char *p, const char *pend,
                             const char *s, const char *send)
{
   // Wildcards match the names between two separators
   const char *star = NULL, *mark = NULL;
   while (s < send) {
      if (p < pend && *p == '*') {
         star = ++p;
         mark = s;
      }
      else if (p < pend && (*p == *s || (*p == '?' && *s != '/')
                            || tolower_iso88591(*p) == *s
                            || (*p == '/' && *s == '.'))) {
         // Paths are in lower case unless two names only differ in case.
         // The name of a package contains a dot.
         p++, s++;
      }
      else if (star != NULL && *mark != '/') {
         p = star;
         s = ++mark;
      }
      else
         return false;
   }

   for (; p < pend && *p == '*'; p++);
   return p == pend;
}

static bool shell_glob_path(const shell_glob_t *g, size_t length,
                            const char *real, const char *wave, int trim)
{
   // Match either the path in the shell or the one in waveforms
   const char *pend = g->pattern + length;
   return shell_glob_match(g->pattern, pend, real, real + strlen(real) - trim)
      || (wave != NULL && shell_glob_match(g->pattern, pend, wave,
                                           wave + strlen(wave) - trim));
}

static void shell_glob_region(tcl_shell_t *sh, const shell_glob_t *g,
                              shell_region_t *r, const char *wave, bool all,
                              bool below)
{
   // Every signal in the region matches if ALL is true.  The last name of
   // the pattern can match in this region and in those inside if BELOW is
   // true.  WAVE is the path in waveforms if it is different.

   const char *last = g->pattern + g->dir + 1;
   const char *pend = g->pattern + g->length;
   const char *path = istr(r->obj.path);
   const size_t base = strlen(path);

   for (unsigned i = r->first; i < r->first + r->count; i++) {
      const shell_object_t *obj = &(sh->signals[i].obj);
      const char *name = istr(obj->path);

      bool match = all || shell_glob_path(g, g->length, name, NULL, 0);
      if (!match && wave != NULL) {
         char *full LOCAL = xasprintf("%s%s", wave, name + base);
         match = shell_glob_path(g, g->length, full, NULL, 0);
      }
      if (!match && below) {
         const char *simple = istr(obj->name);
         match = shell_glob_match(last, pend, simple, simple + strlen(simple));
      }

      if (match)
         mask_set(g->matched, i);
   }

   const shell_region_t *inner = shell_inner_region(sh, r);

   for (unsigned i = r - sh->regions + 1; i < r->next;
        i = sh->regions[i].next) {
      shell_region_t *sub = &(sh->regions[i]);
      const char *name = istr(sub->obj.path);

      if (sub == inner) {
         shell_glob_region(sh, g, sub, wave ?: path, all, below);
         continue;
      }

      // The path of an element of an array does not start with the path of
      // the array and a slash
      char *full LOCAL = NULL;
      if (wave != NULL)
         full = xasprintf("%.*s%s", (int)strlen(wave) - 1, wave,
                          name + base - 1);

      const bool composite = is_signal_scope(sub->scope);
      if (all && !composite && !g->recursive)
         continue;

      bool sub_all = all && (composite || g->recursive), sub_below = below;

      if (!sub_all && (composite || g->recursive)) {
         sub_all = shell_glob_path(g, g->length, name, full, 1);

         if (!sub_all && below) {
            const char *simple = istr(sub->obj.name);
            sub_all = shell_glob_match(last, pend, simple,
                                       simple + strlen(simple));
         }
      }

      if (g->recursive && !below)
         sub_below = shell_glob_path(g, g->dir, name, full, 1);

      shell_glob_region(sh, g, sub, full, sub_all, sub_below);
   }
}

static bool shell_has_members(tree_t where)
{
   // Verilog structures are a single signal
   if (tree_kind(where) != T_VERILOG)
      return false;

   vlog_node_t dt = vlog_get_type(tree_vlog(where));
   return dt != NULL
      && (vlog_kind(dt) == V_STRUCT_DECL || vlog_kind(dt) == V_UNION_DECL);
}

static void shell_glob_signals(tcl_shell_t *sh, const char *pattern,
                               bool recursive, bit_mask_t *matched)
{
   // Names without a slash at the beginning are relative to the top level
   char *name LOCAL = *pattern == '/' || *pattern == '\0'
      ? xstrdup(pattern) : xasprintf("/%s", *pattern == '.' ? pattern + 1
                                     : pattern);
   char *elem LOCAL = shell_element_path(sh, name);
   const char *path = elem ?: name;

   shell_glob_t g = {
      .pattern   = path,
      .length    = strlen(path),
      .recursive = recursive,
      .matched   = matched,
   };

   // A name which is spelled like this comes first as identifiers can
   // contain any character
   shell_object_t *obj = shell_find_object(sh, name);
   if (obj != NULL && obj->kind == SHELL_SIGNAL) {
      mask_set(matched, container_of(obj, shell_signal_t, obj) - sh->signals);
      return;
   }

   shell_region_t *r = shell_named_region(sh, name);
   if (r != NULL && r != sh->regions) {
      shell_glob_region(sh, &g, r, NULL, true, false);
      return;
   }
   else if (r == NULL && strpbrk(path, "*?") == NULL) {
      // Bit or element of a signal or member of a structure
      for (char *p = name + strlen(name) - 1; p > name; p--) {
         const char ch = *p;
         if (ch != '/' && ch != '.' && ch != '(' && ch != '[')
            continue;

         *p = '\0';

         if ((obj = shell_find_object(sh, name)) == NULL)
            continue;
         else if (obj->kind == SHELL_SIGNAL) {
            shell_signal_t *ss = container_of(obj, shell_signal_t, obj);
            if (ch == '(' || ch == '[' || shell_has_members(ss->where))
               mask_set(matched, ss - sh->signals);
         }

         return;
      }

      return;
   }

   while (g.length > 1 && path[g.length - 1] == '/')
      g.length--;

   for (g.dir = MAX(g.length, 1) - 1; g.dir > 0 && path[g.dir] != '/';
        g.dir--);

   // The first region after those of the design is outside of the root
   for (unsigned i = 0; i < sh->allregions; i = sh->regions[i].next) {
      shell_region_t *top = &(sh->regions[i]);
      if (r != NULL)
         shell_glob_region(sh, &g, top, NULL, i == 0 || recursive, false);
      else if (i == 0)
         shell_glob_region(sh, &g, top, NULL, false, recursive && g.dir == 0);
      else {
         // Packages are like regions inside the root region
         const bool below = recursive
            && (g.dir == 0 || shell_glob_path(&g, g.dir, istr(top->obj.path),
                                              NULL, 1));
         const bool all = recursive
            && shell_glob_path(&g, g.length, istr(top->obj.path), NULL, 1);
         shell_glob_region(sh, &g, top, NULL, all, below);
      }
   }
}

static int shell_list_logged(tcl_shell_t *sh, const char *status, bool json)
{
   Tcl_Obj *list = Tcl_NewListObj(0, NULL);
   LOCAL_TEXT_BUF tb = tb_new();

   if (json) {
      json_begin(tb);
      json_now(sh, tb);
      json_key(tb, "recording");
      json_string(tb, status, strlen(status));
      json_key(tb, "names");
      tb_append(tb, '[');
   }

   bool first = true;
   for (unsigned i = 0; sh->dumper != NULL && i < sh->allsignals; i++) {
      const shell_signal_t *ss = &(sh->signals[i]);
      if (!wave_dumper_is_logged(sh->dumper, ss->signal))
         continue;
      else if (json) {
         if (!first)
            tb_append(tb, ',');
         json_string(tb, istr(ss->obj.path), ident_len(ss->obj.path));
      }
      else
         Tcl_ListObjAppendElement(sh->interp, list,
                                  tcl_ident_string(ss->obj.path));
      first = false;
   }

   if (json) {
      Tcl_DecrRefCount(list);
      tb_append(tb, ']');
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(sh->interp, list);
   return TCL_OK;
}

static int shell_cmd_log(ClientData cd, Tcl_Interp *interp,
                         int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;

   const bool on = strcmp(Tcl_GetString(objv[0]), "nolog") != 0;

   bool json = false, recursive = false, status = false;
   int pos = 1;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "--") == 0)
         break;
      else if (strcmp(opt, "-r") == 0 || strcmp(opt, "-recursive") == 0)
         recursive = true;
      else if (strcmp(opt, "-json") == 0)
         json = true;
      else if (strcmp(opt, "-status") == 0 && on)
         status = true;
      else
         return syntax_error(sh, objv);
   }

   static const char *const names[] = {
      [LOG_NONE] = "none",
      [LOG_SOME] = "some",
      [LOG_ALL]  = "all",
   };

   if (pos == objc) {
      if (!on || recursive)
         return syntax_error(sh, objv);

      const char *str = names[LOG_NONE];
      if (sh->dumper != NULL)
         str = names[wave_dumper_log_status(sh->dumper)];

      if (!status)
         return shell_list_logged(sh, str, json);
      else if (json)
         return syntax_error(sh, objv);

      Tcl_SetObjResult(interp, Tcl_NewStringObj(str, -1));
      return TCL_OK;
   }
   else if (status)
      return syntax_error(sh, objv);

   unsigned count = 0;
   if (sh->dumper != NULL) {
      bit_mask_t matched;
      mask_init(&matched, sh->allsignals);

      for (; pos < objc; pos++)
         shell_glob_signals(sh, Tcl_GetString(objv[pos]), recursive, &matched);

      rt_signal_t **signals LOCAL =
         xmalloc_array(sh->allsignals + 1, sizeof(rt_signal_t *));
      for (unsigned i = 0; i < sh->allsignals; i++) {
         rt_signal_t *s = sh->signals[i].signal;
         if (mask_test(&matched, i) && wave_dumper_has(sh->dumper, s))
            signals[count++] = s;
      }

      mask_free(&matched);

      if (!wave_dumper_log(sh->dumper, signals, count, on))
         return tcl_error(sh, "the signals recorded in an FST or VCD file "
                          "cannot change after the first run");
   }

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_now(sh, tb);
      tb_printf(tb, ",\"count\":%u", count);
      json_key(tb, "recording");
      const char *str = names[LOG_NONE];
      if (sh->dumper != NULL)
         str = names[wave_dumper_log_status(sh->dumper)];
      json_string(tb, str, strlen(str));
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(interp, Tcl_NewWideIntObj(count));
   return TCL_OK;
}

static const char coverage_help[] =
   "Write the coverage database\n"
   "\n"
   "Syntax:\n"
   "  coverage save [options] [<file>]\n"
   "\n"
   "Options:\n"
   "  -json\tReply with a single line JSON object.\n"
   "\n"
   "Writes the coverage counts collected so far to the database of the "
   "design, or to <file>. The database is also written when the shell "
   "ends. The counts of all runs since the shell started are added up, "
   "also across restart. The design must be elaborated with coverage "
   "enabled.\n"
   "\n"
   "Examples:\n"
   "  coverage save\n"
   "  coverage save snapshot.ncdb\n";

static int shell_cmd_coverage(ClientData cd, Tcl_Interp *interp,
                              int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (!shell_has_model(sh))
      return TCL_ERROR;
   else if (objc < 2 || strcmp(Tcl_GetString(objv[1]), "save") != 0)
      return syntax_error(sh, objv);

   bool json = false;
   int pos = 2;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-json") == 0)
         json = true;
      else
         return syntax_error(sh, objv);
   }

   if (objc - pos > 1)
      return syntax_error(sh, objv);

   const char *file = pos < objc ? Tcl_GetString(objv[pos]) : NULL;

   if (get_coverage(sh->model) == NULL || sh->handler.save_coverage == NULL)
      return tcl_error(sh, "coverage was not enabled when the design was "
                       "elaborated");

   const char *written =
      (*sh->handler.save_coverage)(file, sh->handler.context);
   if (written == NULL)
      return tcl_error(sh, "cannot write coverage database%s%s: %s",
                       file ? " " : "", file ?: "", strerror(errno));

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      json_key(tb, "file");
      json_string(tb, written, strlen(written));
      tb_printf(tb, ",\"now\":%"PRIi64, model_now(sh->model, NULL));
      return json_reply(sh, tb);
   }

   Tcl_SetObjResult(interp, Tcl_NewStringObj(written, -1));
   return TCL_OK;
}

static const char exit_help[] =
   "Exit the simulator and return a status code\n"
   "\n"
   "Syntax:\n"
   "  exit [-code <integer>]\n"
   "\n"
   "Options:\n"
   "  -code <integer>\tStatus code to return to shell.\n"
   "\n"
   "Without -code this is not zero if a failure ended the simulation.\n";

static int shell_cmd_exit(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   int pos = 1, status = EXIT_SUCCESS;
   bool have_status = false;
   for (const char *opt; (opt = next_option(&pos, objc, objv)); ) {
      if (strcmp(opt, "-code") == 0 && pos < objc) {
         if (Tcl_GetIntFromObj(interp, objv[pos++], &status) != TCL_OK)
            return TCL_ERROR;

         have_status = true;
      }
      else
         goto usage;
   }

   if (pos != objc)
      goto usage;

   shell_finish(sh);

   if (!have_status)
      status = shell_exit_status(sh);

   if (sh->handler.exit != NULL)
      (*sh->handler.exit)(status, sh->handler.context);

   try_quick_exit(status);

   // Tcl_Exit runs the atexit handlers which join the worker threads: wait
   // for pending JIT compilation first as a worker that calls atexit while
   // the main thread holds the C runtime exit lock would never finish
   async_barrier();

   Tcl_Exit(status);

 usage:
   return syntax_error(sh, objv);
}

static const char help_help[] =
   "Display list of commands or detailed help\n"
   "\n"
   "Use $bold$help <command>$$ to display detailed usage of a particular\n"
   "command.\n";

static int shell_cmd_help(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   tcl_shell_t *sh = cd;

   if (objc == 2) {
      const char *which = Tcl_GetString(objv[1]);
      for (int i = 0; i < sh->ncmds; i++) {
         if (strcmp(sh->cmds[i].name, which) == 0) {
            shell_printf(sh, "%s", sh->cmds[i].help);
            return TCL_OK;
         }
      }

      return tcl_error(sh, "invalid command '%s'", which);
   }
   else if (objc != 1)
      return tcl_error(sh, "syntax error, try $bold$help$$");

   shell_printf(sh, "List of supported commands:\n");

   for (shell_cmd_t *c = sh->cmds; c < sh->cmds + sh->ncmds; c++) {
      const int linelen = strchrnul(c->help, '\n') - c->help;
      shell_printf(sh, "  $bold$%-16s$$%.*s\n", c->name, linelen, c->help);
   }

   shell_printf(sh, "\n");
   shell_printf(sh, "Use $bold$help <command>$$ for detailed usage "
                "of a particular command. Standard TCL commands are "
                "also accepted.\n");

   return TCL_OK;
}

static const char copyright_help[] = "Display copyright information";

static int shell_cmd_copyright(ClientData cd, Tcl_Interp *interp,
                               int objc, Tcl_Obj *const objv[])
{
   Tcl_Channel channel = Tcl_GetStdChannel(TCL_STDOUT);

   extern char copy_string[];
   Tcl_WriteChars(channel, copy_string, -1);
   Tcl_WriteChars(channel, "\n", 1);
   Tcl_Flush(channel);
   fflush(stdout);

   return TCL_OK;
}

static const char echo_help[] = "Display value of arguments";

static int shell_cmd_echo(ClientData cd, Tcl_Interp *interp,
                          int objc, Tcl_Obj *const objv[])
{
   Tcl_Channel channel = Tcl_GetStdChannel(TCL_STDOUT);

   for (int i = 1; i < objc; i++) {
      if (i > 1) Tcl_WriteChars(channel, " ", 1);
      Tcl_WriteObj(channel, objv[i]);
   }

   Tcl_WriteChars(channel, "\n", 1);
   Tcl_Flush(channel);
   fflush(stdout);

   return TCL_OK;
}

static char *shell_list_generator(const char *script, const char *text,
                                  int state, int prefix)
{
   static Tcl_Obj *list = NULL;
   static int index, len;
   static Tcl_Size max;

   if (!state) {
      if (Tcl_Eval(rl_shell->interp, script) != TCL_OK)
         return NULL;

      list = Tcl_GetObjResult(rl_shell->interp);

      if (Tcl_ListObjLength(rl_shell->interp, list, &max) != TCL_OK)
         return NULL;

      index = 0;
      len = strlen(text);
   }

   while (index < max) {
      Tcl_Obj *obj;
      if (Tcl_ListObjIndex(rl_shell->interp, list, index++, &obj) != TCL_OK)
         return NULL;

      const char *str = Tcl_GetString(obj);
      if (strncmp(str, text + prefix, len - prefix) == 0) {
         if (prefix == 0)
            return xstrdup(str);
         else {
            assert(len >= prefix);
            const size_t complen = strlen(str);
            char *buf = xmalloc(prefix + complen + 1);
            memcpy(buf, text, prefix);
            memcpy(buf + prefix, str, complen + 1);
            return buf;
         }
      }
   }

   return NULL;
}

static char *shell_command_generator(const char *text, int state)
{
   return shell_list_generator("info commands", text, state, 0);
}

static char *shell_variable_generator(const char *text, int state)
{
   return shell_list_generator("info vars", text, state, 1);
}

static char **shell_tab_completion(const char *text, int start, int end)
{
   rl_attempted_completion_over = 0;

   if (text[0] == '$')
      return rl_completion_matches(text, shell_variable_generator);

   // Determine if we are completing a TCL command or not
   int pos = start - 1;
   for (; pos >= 0 && isspace_iso88591(rl_line_buffer[pos]); pos--);

   if (pos == -1 || rl_line_buffer[pos] == '[')
      return rl_completion_matches(text, shell_command_generator);

   return NULL;
}

static char *shell_completing_get_line(tcl_shell_t *sh)
{
   rl_attempted_completion_function = shell_tab_completion;
   rl_completer_quote_characters = "\"'";
   rl_completer_word_break_characters = " \t\r\n[]{}";
   rl_special_prefixes = "$";
   rl_shell = sh;

   char *buf = readline(sh->prompt);
   if ((buf != NULL) && (*buf != '\0'))
      add_history(buf);

   rl_shell = NULL;
   return buf;
}


static char *shell_raw_get_line(tcl_shell_t *sh)
{
   fputs(sh->prompt, stdout);
   fflush(stdout);

   LOCAL_TEXT_BUF tb = tb_new();

   size_t off = 0;
   for (;;) {
      int ch = fgetc(stdin);
      if (ch != EOF)
         fputc(ch, stdout);

      switch (ch) {
      case EOF:
         return (off > 0) ? tb_claim(tb) : NULL;
      case '\n':
         return tb_claim(tb);
      default:
         tb_append(tb, ch);
      }
   }
}

void shell_print_banner(tcl_shell_t *sh)
{
   extern const char version_string[];
   shell_printf(sh, "\n");

   if (sh->handler.stdout_write == NULL)
      print_centred(version_string);
   else
      shell_printf(sh, "\t%s", version_string);

   static const char blurb[] =
      "\n\nThis program comes with ABSOLUTELY NO WARRANTY. This is free "
      "software, and you are welcome to redistribute it under certain "
      "conditions; type $bold$copyright$$ for details.\n\n"
      "Type $bold$help$$ for a list of supported commands.\n\n";

   shell_printf(sh, blurb);
}

static int shell_stdio_close(ClientData cd, Tcl_Interp *interp)
{
   shell_stdio_t *io = cd;
   io->channel = NULL;
   return 0;
}

#if TCL_MAJOR_VERSION >= 9
static int shell_stdio_close2(void *cd, Tcl_Interp *interp, int flags)
{
   return flags == 0 ? shell_stdio_close(cd, interp) : EINVAL;
}
#endif

static void shell_stdio_watch(ClientData cd, int mask)
{
}

static int shell_stdio_output(ClientData cd, const char *buf, int nchars,
                              int *error)
{
   shell_stdio_t *io = cd;

   if (io->file == stderr)
      fflush(stdout);   // Often redirected to the same file

   bool ok = fwrite(buf, 1, nchars, io->file) == nchars;

   if (io->flush == FLUSH_ALWAYS
       || (io->flush == FLUSH_LINE && memchr(buf, '\n', nchars) != NULL))
      ok &= fflush(io->file) == 0;

   if (ok)
      return nchars;

   *error = errno;
   return -1;
}

static int shell_stdio_handle(ClientData cd, int direction, ClientData *handle)
{
   shell_stdio_t *io = cd;

   if (direction != TCL_WRITABLE)
      return TCL_ERROR;

   // The caller may give the handle to another program
   fflush(io->file);

#ifdef __MINGW32__
   *handle = (ClientData)_get_osfhandle(fileno(io->file));
#else
   *handle = (ClientData)(intptr_t)fileno(io->file);
#endif
   return TCL_OK;
}

static const Tcl_ChannelType stdio_funcs = {
   .typeName = "stdio",
   .version = TCL_CHANNEL_VERSION_5,
   .closeProc = shell_stdio_close,
#if TCL_MAJOR_VERSION >= 9
   .close2Proc = shell_stdio_close2,
#endif
   .watchProc = shell_stdio_watch,
   .getHandleProc = shell_stdio_handle,
   .outputProc = shell_stdio_output,
};

static shell_stdio_t *shell_get_stdio(Tcl_Interp *interp, Tcl_Obj *name)
{
   Tcl_Channel channel = Tcl_GetChannel(interp, Tcl_GetString(name), NULL);
   if (channel == NULL || Tcl_GetChannelType(channel) != &stdio_funcs)
      return NULL;

   return Tcl_GetChannelInstanceData(channel);
}

static int shell_flush_hook(ClientData cd, Tcl_Interp *interp,
                            int objc, Tcl_Obj *const objv[])
{
   const Tcl_CmdInfo *info = cd;

   const int code = (*info->objProc)(info->objClientData, interp, objc, objv);
   if (code != TCL_OK)
      return code;

   shell_stdio_t *io = shell_get_stdio(interp, objv[1]);
   if (io != NULL)
      fflush(io->file);

   return TCL_OK;
}

static int shell_configure_hook(ClientData cd, Tcl_Interp *interp,
                                int objc, Tcl_Obj *const objv[])
{
   const Tcl_CmdInfo *info = cd;

   const int code = (*info->objProc)(info->objClientData, interp, objc, objv);
   if (code != TCL_OK || objc < 4)
      return code;

   shell_stdio_t *io = shell_get_stdio(interp, objv[1]);
   if (io == NULL)
      return TCL_OK;

   for (int i = 2; i + 1 < objc; i += 2) {
      const char *opt = Tcl_GetString(objv[i]);
      const char *value = Tcl_GetString(objv[i + 1]);

      if (strncmp(opt, "-bufferi", 8) == 0) {
         // The channel must not keep output back from the buffer that it
         // shares with the simulation
         switch (value[0]) {
         case 'n': io->flush = FLUSH_ALWAYS; break;
         case 'l': io->flush = FLUSH_LINE; break;
         default:  io->flush = FLUSH_FULL; break;
         }

         Tcl_SetChannelOption(NULL, io->channel, "-buffering", "none");
      }
#ifdef __MINGW32__
      else if (strncmp(opt, "-t", 2) == 0) {
         // Lines end with CR LF unless the script asks for something else
         const bool text =
            strcmp(value, "auto") == 0 || strcmp(value, "crlf") == 0;

         fflush(io->file);
         _setmode(fileno(io->file), text ? _O_TEXT : _O_BINARY);

         if (text)
            Tcl_SetChannelOption(NULL, io->channel, "-translation", "lf");
      }
#endif
   }

   return TCL_OK;
}

static void shell_hook_cmd(tcl_shell_t *sh, const char *name,
                           Tcl_ObjCmdProc *proc, Tcl_CmdInfo *orig)
{
   if (!Tcl_GetCommandInfo(sh->interp, name, orig))
      return;

   Tcl_CmdInfo hook = *orig;
   hook.objProc = proc;
   hook.objClientData = orig;
   Tcl_SetCommandInfo(sh->interp, name, &hook);
}

static void shell_open_stdio(shell_stdio_t *io, FILE *f, const char *name,
                             int type)
{
#ifdef __MINGW32__
   if (isatty(fileno(f)))
      return;   // The console channel of Tcl also converts the encoding
#endif

   if (io->channel == NULL) {
      io->file    = f;
      io->flush   = f == stderr ? FLUSH_ALWAYS : FLUSH_FULL;
      io->channel = Tcl_CreateChannel(&stdio_funcs, name, io, TCL_WRITABLE);

      Tcl_SetChannelOption(NULL, io->channel, "-translation", "lf");
      Tcl_SetChannelOption(NULL, io->channel, "-buffering", "none");

      Tcl_RegisterChannel(NULL, io->channel);
   }

   Tcl_SetStdChannel(io->channel, type);
}

static void shell_open_channels(tcl_shell_t *sh)
{
   // Output of the simulation goes through the C streams so the Tcl
   // channels have to use the same buffers to keep it in order
   static shell_stdio_t out, err;
   shell_open_stdio(&out, stdout, "stdout", TCL_STDOUT);
   shell_open_stdio(&err, stderr, "stderr", TCL_STDERR);

   if (out.channel == NULL)
      Tcl_SetChannelOption(NULL, Tcl_GetStdChannel(TCL_STDOUT),
                           "-buffering", "none");

   shell_hook_cmd(sh, "::flush", shell_flush_hook, &sh->hooks[0]);
   shell_hook_cmd(sh, "::tcl::chan::flush", shell_flush_hook, &sh->hooks[1]);
   shell_hook_cmd(sh, "::fconfigure", shell_configure_hook, &sh->hooks[2]);
   shell_hook_cmd(sh, "::tcl::chan::configure", shell_configure_hook,
                  &sh->hooks[3]);
}

static int compare_shell_cmd(const void *a, const void *b)
{
   return strcmp(((shell_cmd_t *)a)->name, ((shell_cmd_t *)b)->name);
}

static void shell_find_tcl_library(tcl_shell_t *sh)
{
   // Prefer a script library installed next to the executable to the
   // directory compiled into the Tcl library, which may not exist here

   if (getenv("TCL_LIBRARY") != NULL)
      return;

   LOCAL_TEXT_BUF tb = tb_new();
   if (!get_exe_path(tb))
      return;

   // Remove the name of the program and its directory
   int len = tb_len(tb);
   const char *exe = tb_get(tb);
   for (int i = 0; i < 2; i++) {
      do {
         if (--len <= 0)
            return;
      } while (exe[len] != '/' && exe[len] != DIR_SEP[0]);
   }

   tb_trim(tb, len);
   tb_cat(tb, "/lib/tcl" TCL_VERSION);

   char *dir LOCAL = xstrdup(tb_get(tb));
   for (char *p = dir; *p; p++) {
      if (*p == '\\')
         *p = '/';   // The form of file names in Tcl
   }

   char *init LOCAL = xasprintf("%s/init.tcl", dir);
   if (access(init, R_OK) != 0)
      return;

   char *encoding LOCAL = xasprintf("%s/encoding", dir);
   Tcl_Obj *path = Tcl_NewListObj(0, NULL);
   Tcl_IncrRefCount(path);
   Tcl_ListObjAppendElement(NULL, path, Tcl_NewStringObj(encoding, -1));
   Tcl_SetEncodingSearchPath(path);
   Tcl_DecrRefCount(path);

   Tcl_SetVar2(sh->interp, "tcl_library", NULL, dir, TCL_GLOBAL_ONLY);
}

tcl_shell_t *shell_new(tree_t top, jit_t *jit, rt_model_t *m)
{
   tcl_shell_t *sh = xcalloc(sizeof(tcl_shell_t));
#ifdef RL_VERSION_MAJOR
   sh->prompt  = nvc_asprintf("\001$+cyan$\002%%\001$$\002 ");
#else
   sh->prompt  = nvc_asprintf("$+cyan$%%$$ ");
#endif
   sh->interp  = Tcl_CreateInterp();
   sh->top     = top;
   sh->jit     = jit;
   sh->model   = m;
   sh->printer = printer_new();

   sh->interrupt = Tcl_AsyncCreate(shell_interrupt_cb, sh);

   if (isatty(fileno(stdin)))
      sh->getline = shell_completing_get_line;
   else
      sh->getline = shell_raw_get_line;

   const char *vers = Tcl_GetVar2(sh->interp, "tcl_version", NULL,
                                  TCL_GLOBAL_ONLY);
   if (strcmp(vers, TCL_VERSION) != 0)
      fatal("built against TCL %s but runtime loaded %s", TCL_VERSION, vers);

   shell_open_channels(sh);

   shell_find_tcl_library(sh);

   if (Tcl_Init(sh->interp) != 0)
      fatal("%s", Tcl_GetStringResult(sh->interp));

   Tcl_SetVar2(sh->interp, "argv0", NULL, "nvc", TCL_GLOBAL_ONLY);
   Tcl_SetVar2(sh->interp, "argc", NULL, "0", TCL_GLOBAL_ONLY);
   Tcl_SetVar2(sh->interp, "argv", NULL, "", TCL_GLOBAL_ONLY);

   Tcl_LinkVar(sh->interp, "now", (char *)&sh->now_var,
               TCL_LINK_WIDE_INT | TCL_LINK_READ_ONLY);
   Tcl_LinkVar(sh->interp, "deltas", (char *)&sh->deltas_var,
               TCL_LINK_UINT | TCL_LINK_READ_ONLY);
   Tcl_LinkVar(sh->interp, "tcl_interactive", (char *)&sh->interactive_var,
               TCL_LINK_INT | TCL_LINK_READ_ONLY);

   {
      LOCAL_TEXT_BUF tb = tb_new();
      get_data_dir(tb);
      sh->datadir = tb_claim(tb);
   }
   Tcl_LinkVar(sh->interp, "nvc_dataDir", (char *)&sh->datadir,
               TCL_LINK_READ_ONLY | TCL_LINK_STRING);

   call_at_exit(Tcl_Finalize);

   Tcl_DeleteCommand(sh->interp, "exit");

   shell_add_cmd(sh, "help", shell_cmd_help, help_help);
   shell_add_cmd(sh, "exit", shell_cmd_exit, exit_help);
   shell_add_cmd(sh, "copyright", shell_cmd_copyright, copyright_help);
   shell_add_cmd(sh, "find", shell_cmd_find, find_help);
   shell_add_cmd(sh, "run", shell_cmd_run, run_help);
   shell_add_cmd(sh, "step", shell_cmd_step, step_help);
   shell_add_cmd(sh, "breakpoint", shell_cmd_breakpoint, breakpoint_help);
   shell_add_cmd(sh, "when", shell_cmd_when, when_help);
   shell_add_cmd(sh, "nowhen", shell_cmd_nowhen, nowhen_help);
   shell_add_cmd(sh, "stop", shell_cmd_stop, stop_help);
   shell_add_cmd(sh, "stack", shell_cmd_stack, stack_help);
   shell_add_cmd(sh, "locals", shell_cmd_locals, locals_help);
   shell_add_cmd(sh, "restart", shell_cmd_restart, restart_help);
   shell_add_cmd(sh, "examine", shell_cmd_examine, examine_help);
   shell_add_cmd(sh, "exa", shell_cmd_examine, examine_help);
   shell_add_cmd(sh, "force", shell_cmd_force, force_help);
   shell_add_cmd(sh, "noforce", shell_cmd_noforce, noforce_help);
   shell_add_cmd(sh, "deposit", shell_cmd_deposit, deposit_help);
   shell_add_cmd(sh, "readmem", shell_cmd_readmem, readmem_help);
   shell_add_cmd(sh, "log", shell_cmd_log, log_help);
   shell_add_cmd(sh, "nolog", shell_cmd_log, nolog_help);
   shell_add_cmd(sh, "echo", shell_cmd_echo, echo_help);
   shell_add_cmd(sh, "describe", shell_cmd_describe, describe_help);
   shell_add_cmd(sh, "processes", shell_cmd_processes, processes_help);
   shell_add_cmd(sh, "coverage", shell_cmd_coverage, coverage_help);

   shell_add_vhpi_cmds(sh);

   qsort(sh->cmds, sh->ncmds, sizeof(shell_cmd_t), compare_shell_cmd);

   return sh;
}

static void shell_free_objects(tcl_shell_t *sh);
static void shell_free_when(shell_when_t *w);

void shell_free(tcl_shell_t *sh)
{
   printer_free(sh->printer);
   Tcl_AsyncDelete(sh->interrupt);
   Tcl_DeleteInterp(sh->interp);

   for (unsigned i = 0; i < sh->nlbreaks; i++)
      shell_free_line_break(&(sh->lbreaks[i]));

   if (sh->step_command != NULL)
      Tcl_DecrRefCount(sh->step_command);

   if (sh->prochandles != NULL)
      ihash_free(sh->prochandles);

   while (sh->nforces > 0)
      shell_remove_force(sh, sh->nforces - 1);

   while (sh->nwhens > 0)
      shell_free_when(&(sh->whens[--sh->nwhens]));

   shell_free_objects(sh);
   free(sh->whens);
   free(sh->when_text);
   free(sh->forces);
   free(sh->breaks);
   free(sh->lbreaks);
   free(sh->datadir);
   free(sh->prompt);
   free(sh->cmds);
   free(sh);
}

bool shell_eval(tcl_shell_t *sh, const char *script, const char **result)
{
   const bool nested = shell_begin_eval(sh);
   const int code = Tcl_Eval(sh->interp, script);
   relaxed_store(&sh->evaluating, nested);

   switch (code) {
   case TCL_OK:
      if (result != NULL)
         *result = Tcl_GetStringResult(sh->interp);
      return true;
   case TCL_ERROR:
      {
         const char *info = Tcl_GetVar(sh->interp, "::errorInfo", 0);
         if (info != NULL && *info != '\n')
            errorf("%s", info);

         *result = Tcl_GetStringResult(sh->interp);
         if (info == NULL && *result != NULL && **result != '\0')
            errorf("%s", *result);
      }
      return false;
   default:
      warnf("Tcl_Eval returned unknown code %d", code);
      return false;
   }
}

static void count_objects(rt_scope_t *scope, unsigned *nsignals,
                          unsigned *nregions)
{
   *nsignals += scope->aliases.count;
   *nregions += 1;

   for (int i = 0; i < scope->signals.count; i++) {
      if (!(scope->signals.items[i]->shared.flags & SIG_F_HIDDEN))
         *nsignals += 1;
   }

   for (int i = 0; i < scope->children.count;i ++)
      count_objects(scope->children.items[i], nsignals, nregions);
}

static tree_t find_port_decl(rt_scope_t *scope, tree_t where)
{
   // Elements of a composite port belong to the port
   for (; is_signal_scope(scope); scope = scope->parent)
      where = scope->where;

   if (tree_kind(where) == T_PORT_DECL)
      return where;
   else if (tree_kind(where) == T_VERILOG) {
      // Verilog ports are translated to VHDL port declarations with the
      // same name as the net or variable
      const int nports = tree_ports(scope->where);
      for (int i = 0; i < nports; i++) {
         tree_t p = tree_port(scope->where, i);
         if (tree_ident(p) == tree_ident(where))
            return p;
      }
   }

   return NULL;
}

static vlog_node_t find_vlog_port(rt_scope_t *scope, tree_t where)
{
   // An instance in a Verilog module has no VHDL port declarations
   tree_t block = scope->where;
   if (tree_kind(where) != T_VERILOG || tree_kind(block) != T_BLOCK
       || tree_decls(block) == 0)
      return NULL;

   tree_t hier = tree_decl(block, 0);
   if (tree_kind(hier) != T_HIER || !tree_has_ref(hier))
      return NULL;

   tree_t wrap = tree_ref(hier);
   if (tree_kind(wrap) != T_VERILOG)
      return NULL;

   vlog_node_t body = tree_vlog(wrap);
   if (vlog_kind(body) != V_INST_BODY)
      return NULL;

   const int nports = vlog_ports(body);
   for (int i = 0; i < nports; i++) {
      vlog_node_t p = vlog_ref(vlog_port(body, i));
      if (vlog_ident(p) == tree_ident(where))
         return p;
   }

   return NULL;
}

static const void *shell_scope_data(tcl_shell_t *sh, rt_scope_t *scope,
                                    tree_t where)
{
   // Location of the bounds and pointers of a signal or an element of one
   if (scope->kind == SCOPE_INSTANCE) {
      const void *context = NULL;
      if (scope->privdata != MPTR_INVALID)
         context = *mptr_get(scope->privdata);

      if (context == NULL)
         return NULL;

      jit_handle_t handle = jit_lazy_compile(sh->jit, scope->name);
      ident_t name;
      ptrdiff_t offset;
      for (int nth = 0; jit_get_frame_var_info(sh->jit, handle, nth, &name,
                                               &offset); nth++) {
         if (name == tree_ident(where))
            return context + offset;
      }

      return NULL;
   }
   else if (!is_signal_scope(scope))
      return NULL;

   const void *base = shell_scope_data(sh, scope->parent, scope->where);
   if (base == NULL)
      return NULL;

   type_t type = tree_type(scope->where);
   if (scope->kind == SCOPE_ARRAY) {
      const jit_layout_t *l = signal_layout_of(type);
      return l->parts[0].class == LC_EXTERNAL ? *(const void **)base : base;
   }

   const jit_layout_t *l = signal_layout_of(type_elem_recur(type));
   return base + l->parts[tree_pos(where)].offset;
}

typedef struct {
   int64_t left;
   int64_t length;
   bool    up;
   bool    last;    // Last dimension of an array type
} shell_dim_t;

typedef A(shell_dim_t) dim_list_t;

static void shell_scope_dims(tcl_shell_t *sh, rt_scope_t *scope,
                             dim_list_t *list)
{
   // All dimensions of an array of records, which has one child for each
   // record.  The list is empty if they are not known.
   type_t type = tree_type(scope->where);

   const ffi_dim_t *stored = NULL;
   const jit_layout_t *l = signal_layout_of(type);
   const layout_part_t *part = &(l->parts[l->nparts - 1]);
   if (part->class == LC_BOUNDS) {
      const void *data = shell_scope_data(sh, scope->parent, scope->where);
      if (data != NULL)
         stored = data + part->offset;
   }

   int64_t total = 1;
   for (type_t t = type; type_is_array(t); t = type_elem(t)) {
      const int ndims = dimension_of(t);
      for (int i = 0; i < ndims; i++) {
         shell_dim_t dim = { .last = i == ndims - 1 };
         int64_t low, high;
         tree_t r;
         if (!type_is_unconstrained(t)
             && folded_bounds((r = range_of(t, i)), &low, &high)) {
            dim.up     = tree_subkind(r) == RANGE_TO;
            dim.left   = dim.up ? low : high;
            dim.length = MAX(high - low + 1, 0);
         }
         else if (stored != NULL) {
            const ffi_dim_t *d = &(stored[list->count]);
            dim.up     = ffi_array_dir(d->length) == RANGE_TO;
            dim.left   = d->left;
            dim.length = ffi_array_length(d->length);
         }
         else {
            ARESIZE(*list, 0);
            return;
         }

         total *= dim.length;
         APUSH(*list, dim);
      }
   }

   if (total != scope->children.count)
      ARESIZE(*list, 0);
}

static void shell_element_name(const dim_list_t *dims, int nth, text_buf_t *tb)
{
   if (dims->count == 0) {
      tb_printf(tb, "(%d)", nth);
      return;
   }

   int64_t stride = 1;
   for (int i = 1; i < dims->count; i++)
      stride *= dims->items[i].length;

   bool first = true;
   for (int i = 0; i < dims->count; i++) {
      const shell_dim_t *d = &(dims->items[i]);
      const int64_t pos = nth / stride;
      nth %= stride;
      tb_printf(tb, "%c%"PRIi64"%s", first ? '(' : ',',
                d->up ? d->left + pos : d->left - pos, d->last ? ")" : "");
      first = d->last;

      if (i + 1 < dims->count)
         stride /= dims->items[i + 1].length;
   }
}

static void recurse_objects(tcl_shell_t *sh, rt_scope_t *scope, ident_t name,
                            text_buf_t *path, shell_signal_t **sptr,
                            shell_region_t **rptr)
{
   const int base = tb_len(path);

   shell_region_t *r = (*rptr)++;
   r->scope = scope;
   r->first = *sptr - sh->signals;
   r->obj.kind = SHELL_REGION;
   r->obj.name = name;
   r->obj.path = ident_new(tb_get(path));

   shell_add_object(sh, &(r->obj));

   shell_names_t names;
   shell_object_names(scope, &names);

   for (int i = 0; i < scope->signals.count; i++) {
      if (scope->signals.items[i]->shared.flags & SIG_F_HIDDEN)
         continue;

      shell_signal_t *ss = (*sptr)++;
      ss->signal = scope->signals.items[i];
      ss->where = shell_port_net(scope, ss->signal->where);
      ss->scope = scope;
      ss->port = find_port_decl(scope, ss->signal->where);
      ss->vport = find_vlog_port(scope, ss->where);
      ss->obj.kind = SHELL_SIGNAL;
      ss->obj.name = shell_unique_name(&names, tree_ident(ss->where));
      ss->owner = sh;

      tb_istr(path, ss->obj.name);
      ss->obj.path = ident_new(tb_get(path));
      tb_trim(path, base);

      shell_add_object(sh, &(ss->obj));
   }

   for (int i = 0; i < scope->aliases.count; i++) {
      rt_alias_t *a = scope->aliases.items[i];

      shell_signal_t *ss = (*sptr)++;
      ss->signal = a->signal;
      ss->where = shell_port_net(scope, a->where);
      ss->scope = scope;
      ss->offset = a->offset;
      ss->port = find_port_decl(scope, a->where);
      ss->vport = find_vlog_port(scope, ss->where);
      ss->obj.kind = SHELL_SIGNAL;
      ss->obj.name = shell_unique_name(&names, tree_ident(a->where));
      ss->owner = sh;

      tb_istr(path, ss->obj.name);
      ss->obj.path = ident_new(tb_get(path));
      tb_trim(path, base);

      shell_add_object(sh, &(ss->obj));
   }

   shell_free_names(&names);

   r->count = *sptr - sh->signals - r->first;

   if (scope->kind == SCOPE_ARRAY) {
      dim_list_t dims = AINIT;
      shell_scope_dims(sh, scope, &dims);

      LOCAL_TEXT_BUF tb = tb_new();
      for (int i = 0; i < scope->children.count; i++) {
         tb_rewind(tb);
         tb_istr(tb, name);
         shell_element_name(&dims, i, tb);

         // Replace the name of the array at the end of the path
         tb_trim(path, base - ident_len(name) - 1);
         tb_cat(path, tb_get(tb));
         tb_append(path, '/');
         recurse_objects(sh, scope->children.items[i],
                         ident_new(tb_get(tb)), path, sptr, rptr);
      }

      tb_trim(path, base - ident_len(name) - 1);
      tb_istr(path, name);
      tb_append(path, '/');

      ACLEAR(dims);
   }
   else {
      shell_region_names(scope, &names);

      for (int i = 0; i < scope->children.count; i++) {
         rt_scope_t *child = scope->children.items[i];
         ident_t id = shell_unique_name(&names, tree_ident(child->where));
         tb_istr(path, id);
         tb_append(path, '/');
         recurse_objects(sh, child, id, path, sptr, rptr);
         tb_trim(path, base);
      }

      shell_free_names(&names);
   }

   r->next = *rptr - sh->regions;
}

static void shell_free_objects(tcl_shell_t *sh)
{
   for (unsigned i = 0; i < sh->allregions; i++)
      free(sh->regions[i].values);

   hash_free(sh->namemap);
   if (sh->foldmap != NULL)
      hash_free(sh->foldmap);
   free(sh->signals);
   free(sh->regions);
}

static bool shell_has_name(tcl_shell_t *sh, text_buf_t *path)
{
   // True if there is an object or region with this path
   char *region LOCAL = xasprintf("%s/", tb_get(path));
   return hash_get(sh->namemap, ident_new(tb_get(path))) != NULL
      || hash_get(sh->namemap, ident_new(region)) != NULL;
}

static void shell_create_objects(tcl_shell_t *sh)
{
   if ((sh->root = find_scope(sh->model, tree_stmt(sh->top, 0))) == NULL)
      fatal_trace("cannot find root scope");

   const rt_scope_t *top = root_scope(sh->model);

   sh->nsignals = sh->nregions = 0;
   count_objects(sh->root, &sh->nsignals, &sh->nregions);

   for (int i = 0; i < top->children.count; i++) {
      rt_scope_t *s = top->children.items[i];
      if (s != sh->root && s->kind == SCOPE_INSTANCE)
         count_objects(s, &sh->nsignals, &sh->nregions);
   }

   // VHDL packages with signals come at the end
   SCOPED_A(rt_scope_t *) others = AINIT;
   sh->allsignals = sh->nsignals;
   sh->allregions = sh->nregions;

   for (int i = 0; i < top->children.count; i++) {
      rt_scope_t *s = top->children.items[i];
      if (s == sh->root || s->kind == SCOPE_INSTANCE)
         continue;

      unsigned nsignals = 0, nregions = 0;
      count_objects(s, &nsignals, &nregions);
      if (nsignals > 0) {
         APUSH(others, s);
         sh->allsignals += nsignals;
         sh->allregions += nregions;
      }
   }

   sh->signals = xcalloc_array(sh->allsignals, sizeof(shell_signal_t));
   sh->regions = xcalloc_array(sh->allregions, sizeof(shell_region_t));
   sh->namemap = hash_new(1 + sh->allsignals * 2);
   sh->foldmap = NULL;

   text_buf_t *path = tb_new();
   shell_signal_t *sptr = sh->signals;
   shell_region_t *rptr = sh->regions;
   tb_cat(path, "/");
   recurse_objects(sh, sh->root, ident_downcase(tree_ident(sh->root->where)),
                   path, &sptr, &rptr);

   // The other top-level units and the packages have a path that starts
   // with their name
   for (int i = 0; i < top->children.count; i++) {
      rt_scope_t *s = top->children.items[i];
      if (s == sh->root || s->kind != SCOPE_INSTANCE)
         continue;

      tb_rewind(path);
      tb_printf(path, "/%s", istr(ident_downcase(tree_ident(s->where))));
      while (shell_has_name(sh, path))
         tb_append(path, '_');

      ident_t name = ident_new(tb_get(path) + 1);
      tb_append(path, '/');
      recurse_objects(sh, s, name, path, &sptr, &rptr);
   }

   assert(sptr == sh->signals + sh->nsignals);
   assert(rptr == sh->regions + sh->nregions);

   for (int i = 0; i < others.count; i++) {
      ident_t name = ident_downcase(tree_ident(others.items[i]->where));
      tb_rewind(path);
      tb_printf(path, "/%s/", istr(name));
      recurse_objects(sh, others.items[i], name, path, &sptr, &rptr);
   }

   assert(sptr == sh->signals + sh->allsignals);
   assert(rptr == sh->regions + sh->allregions);
   tb_free(path);
}

void shell_reset(tcl_shell_t *sh)
{
   model_set_pause_cb(sh->model, shell_pause_cb, sh);
   model_reset(sh->model);
   shell_update_status(sh);
   shell_create_objects(sh);
   shell_update_now(sh);
}

void shell_set_dumper(tcl_shell_t *sh, wave_dumper_t *wd)
{
   sh->dumper = wd;
}

static void shell_keep_forces(tcl_shell_t *sh)
{
   // Keep the parts of the forces entered in the shell that are still
   // in effect, one entry for each contiguous range
   shell_drop_released(sh);

   const unsigned count = sh->nforces;
   if (count == 0)
      return;

   for (unsigned i = 0; i < count; i++) {
      if (sh->forces[i].stimulus != NULL) {
         // The whole list is applied again from time zero
         model_stop_stimulus(sh->model, sh->forces[i].stimulus);

         const shell_force_t copy = sh->forces[i];
         *shell_new_force(sh, copy.signal, copy.offset, copy.width) = copy;
         sh->forces[i] = (shell_force_t){};
         continue;
      }

      const unsigned signal = sh->forces[i].signal;
      const unsigned offset = sh->forces[i].offset;
      const unsigned end = offset + sh->forces[i].width;
      const uint8_t *value = sh->forces[i].value;
      rt_signal_t *s = sh->signals[signal].signal;
      const size_t size = signal_size(s);

      unsigned lo = 0, hi = 0;
      rt_nexus_t *n = &(s->nexus);
      for (int j = 0; j < s->n_nexus; j++, n = n->chain) {
         const unsigned first = n->offset / n->size;
         if (!(n->flags & NET_F_FORCED) || first >= end
             || first + n->width <= offset)
            continue;

         const unsigned nlo = MAX(first, offset);
         if (lo == hi || hi != nlo) {
            if (lo < hi)
               shell_append_force(sh, signal, lo, hi - lo,
                                  value + (lo - offset) * size);
            lo = nlo;
         }
         hi = MIN(first + n->width, end);
      }

      if (lo < hi)
         shell_append_force(sh, signal, lo, hi - lo,
                            value + (lo - offset) * size);
   }

   for (unsigned i = 0; i < count; i++)
      shell_free_force(&(sh->forces[i]));

   sh->nforces -= count;
   memmove(sh->forces, sh->forces + count,
           sh->nforces * sizeof(shell_force_t));
}

static int shell_restart(tcl_shell_t *sh, bool json)
{
   const unsigned flags = sh->restart;
   sh->restart = 0;

   if (flags & RESTART_NOFORCE) {
      while (sh->nforces > 0)
         shell_remove_force(sh, sh->nforces - 1);
   }
   else
      shell_keep_forces(sh);

   if (flags & RESTART_NOBREAK) {
      for (unsigned i = 0; i < sh->nlbreaks; i++)
         shell_free_line_break(&(sh->lbreaks[i]));

      sh->nlbreaks = sh->nbreaks = 0;
      shell_delete_whens(sh);
   }

   for (unsigned i = 0; i < sh->nlbreaks; i++)
      sh->lbreaks[i].hits = 0;

   // Initialisation does not stop at breakpoints, as at the first start;
   // the next run or step installs the hook again
   shell_cancel_step(sh);
   jit_set_debug_hook(sh->jit, NULL, NULL);

   if (sh->prochandles != NULL) {
      ihash_free(sh->prochandles);
      sh->prochandles = NULL;
   }

   shell_free_objects(sh);

   // The host replaces the model with a new one that has been reset
   sh->model = (*sh->handler.restart)(sh->handler.context);
   sh->exit_status = EXIT_SUCCESS;
   shell_update_status(sh);
   model_set_pause_cb(sh->model, shell_pause_cb, sh);

   shell_create_objects(sh);

   for (unsigned i = 0; i < sh->nforces; i++) {
      const shell_force_t *f = &(sh->forces[i]);
      rt_signal_t *s = sh->signals[f->signal].signal;
      if (f->stimulus != NULL) {
         f->stimulus->signal = s;
         model_start_stimulus(sh->model, f->stimulus);
      }
      else
         model_force(sh->model, s, f->value, f->offset, f->width);
   }

   shell_bind_whens(sh);
   shell_update_now(sh);

   if (json) {
      LOCAL_TEXT_BUF tb = tb_new();
      json_begin(tb);
      tb_printf(tb, ",\"now\":%"PRIi64",\"delta\":%u", sh->now_var,
                sh->deltas_var);
      tb_printf(tb, ",\"status\":\"restarted\",\"breakpoints\":%u,"
                "\"forces\":%u", sh->nbreaks + sh->nlbreaks + sh->nwhens,
                sh->nforces);
      return json_reply(sh, tb);
   }

   Tcl_ResetResult(sh->interp);
   return TCL_OK;
}

void shell_interact(tcl_shell_t *sh)
{
   sh->interactive_var = 1;
   Tcl_UpdateLinkedVar(sh->interp, "tcl_interactive");

   // Ctrl-C ends a run but must not end the shell
   set_ctrl_c_handler(shell_ctrl_c_handler, sh);

   shell_print_banner(sh);

   char *line;
   while (!sh->quit && (line = (*sh->getline)(sh))) {
      const char *result = NULL;
      if (shell_eval(sh, line, &result) && *result != '\0')
         nvc_printf("$+black$%s$$\n", result);

      free(line);
   }

   set_ctrl_c_handler(NULL, NULL);

   sh->interactive_var = 0;
   Tcl_UpdateLinkedVar(sh->interp, "tcl_interactive");
}

bool shell_do(tcl_shell_t *sh, const char *file)
{
   Tcl_SetVar2(sh->interp, "argv0", NULL, file, TCL_GLOBAL_ONLY);

   // Ctrl-C raises an error in the script
   set_ctrl_c_handler(shell_ctrl_c_handler, sh);

   const bool nested = shell_begin_eval(sh);
   const int code = Tcl_EvalFile(sh->interp, file);
   relaxed_store(&sh->evaluating, nested);

   set_ctrl_c_handler(NULL, NULL);

   switch (code) {
   case TCL_OK:
      return true;
   case TCL_ERROR:
      {
         const char *info = Tcl_GetVar(sh->interp, "::errorInfo", 0);
         if (info != NULL && *info != '\n')
            errorf("%s", info);
         else {
            const char *str = Tcl_GetStringResult(sh->interp);
            if (str != NULL && *str != '\0')
               errorf("%s", str);
         }

         return false;
      }
   default:
      warnf("Tcl_Eval returned unknown code %d", code);
      return false;
   }
}

static int shell_redirect_close(ClientData cd, Tcl_Interp *interp)
{
   return EINVAL;
}

#if TCL_MAJOR_VERSION >= 9
static int shell_redirect_close2(void *instanceData, Tcl_Interp *interp,
                                 int flags)
{
   return EINVAL;
}
#endif

static void shell_redirect_watch(ClientData cd, int mask)
{
}

static int shell_redirect_output(ClientData cd, const char *buf, int nchars,
                                 int *error)
{
   tcl_shell_t *sh = untag_pointer(cd, tcl_shell_t);
   switch (pointer_tag(cd)) {
   case 0:
      (*sh->handler.stdout_write)(buf, nchars, sh->handler.context);
      break;
   case 1:
      (*sh->handler.stderr_write)(buf, nchars, sh->handler.context);
      break;
   default:
      fatal_trace("invalid channel number %"PRIiPTR, pointer_tag(cd));
   }

   return nchars;
}

static const Tcl_ChannelType redirect_funcs = {
   .typeName = "redirect",
   .version = TCL_CHANNEL_VERSION_5,
   .closeProc = shell_redirect_close,
#if TCL_MAJOR_VERSION >= 9
   .close2Proc = shell_redirect_close2,
#endif
   .watchProc = shell_redirect_watch,
   .outputProc = shell_redirect_output,
};

void shell_set_handler(tcl_shell_t *sh, const shell_handler_t *h)
{
   sh->handler = *h;

   if (h->stdout_write != NULL) {
      Tcl_Channel chan = Tcl_CreateChannel(&redirect_funcs, "redirect0",
                                           tag_pointer(sh, 0), TCL_WRITABLE);
      Tcl_SetChannelOption(NULL, chan, "-translation", "lf");
      Tcl_SetChannelOption(NULL, chan, "-buffering", "line");
      Tcl_SetChannelOption(NULL, chan, "-encoding", "utf-8");

      Tcl_RegisterChannel(sh->interp, chan);
      Tcl_SetStdChannel(chan, TCL_STDOUT);
   }

   if (h->stderr_write != NULL) {
      Tcl_Channel chan = Tcl_CreateChannel(&redirect_funcs, "redirect1",
                                           tag_pointer(sh, 1), TCL_WRITABLE);
      Tcl_SetChannelOption(NULL, chan, "-translation", "lf");
      Tcl_SetChannelOption(NULL, chan, "-buffering", "none");
      Tcl_SetChannelOption(NULL, chan, "-encoding", "utf-8");

      Tcl_RegisterChannel(sh->interp, chan);
      Tcl_SetStdChannel(chan, TCL_STDERR);
   }
}
