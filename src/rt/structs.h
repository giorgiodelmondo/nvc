//
//  Copyright (C) 2011-2023  Nick Gasson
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

#ifndef _RT_STRUCTS_H
#define _RT_STRUCTS_H

#include "prim.h"
#include "array.h"
#include "mask.h"
#include "jit/jit.h"
#include "jit/jit-ffi.h"
#include "rt/defs.h"
#include "rt/mspace.h"
#include "thread.h"

typedef void *(*value_fn_t)(rt_nexus_t *);

typedef A(rt_scope_t *) scope_list_t;
typedef A(rt_prop_t *) prop_list_t;
typedef A(rt_signal_t *) signal_list_t;
typedef A(rt_proc_t *) proc_list_t;
typedef A(rt_alias_t *) alias_list_t;

typedef enum {
   W_PROC, W_WATCH, W_PROPERTY, W_TRANSFER, W_TRIGGER, W_INPUT,
} wakeable_kind_t;

typedef enum {
   FUNC_TRIGGER, OR_TRIGGER, CMP_TRIGGER, LEVEL_TRIGGER
} trigger_kind_t;

typedef struct {
   wakeable_kind_t kind : 8;
   unsigned        pending : 1;
   unsigned        postponed : 1;
   unsigned        delayed : 1;
   unsigned        zombie : 1;
   unsigned        reschedule : 1;
   unsigned        reactive : 1;    // Belongs to a program
   unsigned        armed : 1;       // Sensitivity is never cleared
   unsigned        resumed : 1;     // Run again without the trigger
   unsigned        comb : 1;        // Procedure always_comb or always_latch
   rt_trigger_t   *trigger;
} rt_wakeable_t;

typedef struct _rt_trigger {
   rt_wakeable_t   wakeable;
   jit_handle_t    handle;
   unsigned        nargs;
   uint64_t        epoch;
   uint64_t        hash;
   void           *pending;
   rt_trigger_t   *chain;
   trigger_kind_t  kind;
   bool            level_only;
   bool            armed;       // Woken by the events on its signals
   bool            keep;        // Not only the operand of another trigger
   unsigned        count;       // Number of times this was true
   jit_scalar_t    result;
   jit_scalar_t    args[];
} rt_trigger_t;

typedef struct {
   rt_proc_t *waiter;     // Suspended parent process or NULL
   unsigned   remaining;  // Processes which must finish to resume it
   unsigned   refs;       // Processes still running
} rt_join_t;

// Stages of the report of a deferred assertion, see 1800-2023 section 16.4
typedef enum {
   REPORT_NONE,
   REPORT_OBSERVED,    // Declared with assert #0
   REPORT_FINAL,       // Declared with assert final
   REPORT_QUEUED,      // Waiting for the end of the active regions
} report_stage_t;

typedef struct _rt_message {
   struct _rt_message *next;
   struct _rt_message *chain;    // All messages of the model
   struct _rt_message *back;
   uint64_t            tag;      // Identifies the type
   unsigned            nwords;
   uint64_t            words[];
} rt_message_t;

typedef struct _rt_waiter {
   struct _rt_waiter  *next;
   struct _rt_waiter **link;     // Pointer to this in the list
   rt_proc_t          *proc;
   rt_message_t       *message;  // Of a process which waits for space
   uint64_t            tag;
   int64_t             keys;
   bool                peek;
} rt_waiter_t;

// A semaphore or mailbox
typedef struct {
   rt_message_t  *messages;
   rt_message_t **tail;
   rt_waiter_t   *waiters;
   rt_waiter_t  **last;
   int64_t        count;     // Number of messages or keys
   int64_t        bound;
} rt_queue_t;

// Only for processes which are related by a fork or wait for a queue
typedef struct {
   rt_proc_t    *parent;
   rt_join_t    *join;
   rt_trigger_t *armed;     // Trigger that would resume the process
   uint64_t      serial;
   int64_t       status;
   int64_t       block;     // Number of the block if it can be disabled
   bool          waiting;   // Suspended until all children have finished
   bool          adopted;   // Original parent process has finished
   bool          done;
   bool          killed;
   bool          orphan;    // Process with the assertion has finished
   bool          keep;      // Next resumption does not cancel reports
   report_stage_t report : 8;
   proc_list_t   children;
   rt_queue_t   *queue;     // Suspended until this has a message or keys
   rt_waiter_t  *waiter;
   rt_message_t *message;   // Received while the process was suspended
   unsigned      handle;    // Position in the table of handles or zero
   unsigned      origin;    // Handle of an ancestor which has finished
} rt_fork_t;

typedef enum {
   PROCESS_FINISHED, PROCESS_RUNNING, PROCESS_WAITING, PROCESS_SUSPENDED,
   PROCESS_KILLED
} process_state_t;

// Object of the process class, see 1800-2023 section 9.7
typedef struct {
   rt_proc_t       *proc;    // NULL if it has terminated
   rt_queue_t      *queue;   // Processes which wait for this one
   process_state_t  state;
   rt_proc_t       *root;    // Where to find its descendants once finished
   unsigned         origin;  // Handle of an ancestor which finished later
} rt_handle_t;

// A process whose runs have no effect until something it uses changes
typedef struct {
   rt_wakeable_t  input;     // Pending if a signal used by the body changed
   bool           started;   // Reached the event control for the first time
   bool           quiet;     // The last run only assigned current values
   unsigned       busy;      // Number of runs since the last idle one
   unsigned       count;
   unsigned       max;
   void         **updates;   // Nexuses assigned by the last run, tagged
} rt_idle_t;

typedef struct _rt_proc {
   rt_wakeable_t  wakeable;
   tree_t         where;
   ident_t        name;
   tlab_t        *tlab;
   rt_scope_t    *scope;
   mptr_t         privdata;
   rt_fork_t     *fork;
   rt_idle_t     *idle;
   ffi_closure_t  closure;   // Has a flexible member
} rt_proc_t;

STATIC_ASSERT(sizeof(rt_proc_t) <= 128);

typedef struct _rt_prop {
   rt_wakeable_t  wakeable;
   psl_node_t     where;
   ident_t        name;
   jit_handle_t   handle;
   rt_scope_t    *scope;
   bit_mask_t     state;
   bit_mask_t     newstate;
   mptr_t         privdata;
   bool           strong;
} rt_prop_t;

typedef union {
   uint8_t   bytes[8];
   uint64_t  qword;
   void     *ext;
} rt_value_t;

STATIC_ASSERT(sizeof(rt_value_t) == 8);

struct waveform {
   uint64_t    when;
   waveform_t *next;
   rt_value_t  value;
};

STATIC_ASSERT(sizeof(waveform_t) <= 24);

typedef struct {
   unsigned       count;
   unsigned       max;
   rt_wakeable_t *wake[];
} rt_pending_t;

typedef enum {
   SOURCE_DRIVER,
   SOURCE_PORT,
   SOURCE_FORCING,
   SOURCE_ASSIGN,       // Procedural assign, overridden by a force
   SOURCE_DEPOSIT,
   SOURCE_ACTIVE,
} source_kind_t;

typedef struct {
   rt_proc_t  *proc;
   rt_nexus_t *nexus;
   waveform_t  waveforms;
} rt_driver_t;

typedef struct {
   rt_nexus_t *output;
   rt_nexus_t *input;
} rt_port_t;

typedef struct {
   rt_nexus_t *nexus;
   waveform_t  waveforms;
   void       *context;    // Of the statement that forced the signal
} rt_pseudo_t;

typedef struct _rt_source {
   rt_source_t    *chain_input;
   rt_source_t    *chain_output;
   source_kind_t   tag;
   unsigned        disconnected : 1;
   unsigned        fastqueued : 1;
   unsigned        sigqueued : 1;
   unsigned        was_active : 1;
   unsigned        site : 28;     // Number of the statement for a force
   union {
      rt_port_t      port;
      rt_driver_t    driver;
      rt_pseudo_t    pseudo;
      rt_wakeable_t *wakeable;
   } u;
} rt_source_t;

STATIC_ASSERT(sizeof(rt_source_t) <= 64);

typedef struct {
   ffi_closure_t closure;
   res_flags_t   flags;
   int8_t        tab2[16][16];
   int8_t        tab1[16];
} res_memo_t;

typedef struct _rt_nexus {
   rt_nexus_t    *chain;
   rt_signal_t   *signal;
   uint32_t       offset;
   delta_cycle_t  active_delta;
   delta_cycle_t  event_delta;
   uint32_t       width;
   net_flags_t    flags : 12;
   net_flags_t    size : 4;      // Bytes in each element, at most eight
   uint8_t        n_sources;
   uint8_t        rank;
   uint64_t       last_event;
   void          *pending;
   rt_source_t   *outputs;
   void          *free_value;
   rt_source_t    sources;
} rt_nexus_t;

STATIC_ASSERT(sizeof(rt_nexus_t) <= 128);

// The code generator knows the layout of this struct
typedef struct _sig_shared {
   uint32_t    size;
   sig_flags_t flags;
   uint8_t     data[];
} sig_shared_t;

#define INDEX_LEVELS 3

typedef struct {
   int         how;
   uint64_t   *used[INDEX_LEVELS];   // Entries of the level below in use
   rt_nexus_t *nexus[];
} rt_index_t;

typedef struct _rt_switch rt_switch_t;

typedef struct _rt_switch {
   rt_proc_t      *proc;
   rt_nexus_t     *ends[2];
   rt_switch_t    *chain[2];      // Next switch connected to each end
   switch_state_t  state;
   bool            resistive;
} rt_switch_t;

typedef struct _rt_signal {
   tree_t        where;
   rt_scope_t   *parent;
   rt_index_t   *index;
   res_memo_t   *resolution;
   nvc_lock_t    lock;
   uint32_t      offset;
   uint32_t      n_nexus;
   rt_nexus_t    nexus;
   sig_shared_t  shared;
} rt_signal_t;

STATIC_ASSERT(sizeof(rt_signal_t) + 8 <= 192);

typedef struct _rt_transfer rt_transfer_t;

typedef struct {
   int64_t values[12];            // For each transition
   int64_t due;                   // Time of the pending change
   uint8_t last;                  // Value when the last change started
} rt_port_delay_t;

typedef struct _rt_transfer {
   rt_wakeable_t  wakeable;
   rt_proc_t     *proc;
   rt_nexus_t    *target;
   rt_nexus_t    *source;
   int64_t        after;
   int64_t        reject;
   unsigned       count;
   unsigned       offset;         // Of the first bit in the port
   rt_transfer_t *chain;          // For another part of the same port
   rt_port_delay_t *delays;       // For each bit, see model_port_delay
} rt_transfer_t;

typedef struct _rt_alias {
   tree_t       where;
   rt_signal_t *signal;
   uint32_t     offset;
} rt_alias_t;

typedef enum {
   SCOPE_F_RESOLVED = (1 << 0)
} rt_scope_flags_t;

typedef struct _rt_scope {
   signal_list_t    signals;
   proc_list_t      procs;
   alias_list_t     aliases;
   prop_list_t      properties;
   rt_scope_kind_t  kind;
   rt_scope_flags_t flags;
   unsigned         size;   // For signal scopes
   unsigned         offset;
   ident_t          name;
   tree_t           where;
   mptr_t           privdata;
   rt_scope_t      *parent;
   scope_list_t     children;
   hash_t          *hier_refs;   // See bind_hier_ref
   unsigned         n_initial;   // Running initial procedures of a program
} rt_scope_t;

typedef struct _rt_watch {
   rt_wakeable_t   wakeable;
   sig_event_fn_t  fn;
   rt_watch_t     *chain_all;
   rt_watch_t    **chain_prev;   // Pointer to this watch in the list
   void           *user_data;
   unsigned        num_slots;
   unsigned        next_slot;
   rt_signal_t    *signals[];
} rt_watch_t;

// Values forced on a signal at later times from outside the simulation
typedef struct _rt_stimulus {
   rt_stimulus_t  *chain;
   rt_signal_t    *signal;
   unsigned        offset;
   unsigned        width;
   release_mode_t  mode;       // Used to release the signal at cancel time
   unsigned        count;      // Number of values in the list
   unsigned        next;       // Index of the next value to apply
   int             current;    // Index of the value in effect or -1
   uint64_t        start;      // Absolute time the list starts
   uint64_t        base;       // Start of the current repeat period
   uint64_t        period;     // Zero if the list is not repeated
   uint64_t        cancel;     // Relative to start or zero if never
   bool            queued;
   bool            released;
   uint64_t       *times;      // Relative to start of each period
   uint8_t        *values;
} rt_stimulus_t;

#endif  // _RT_STRUCTS_H
