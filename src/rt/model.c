//
//  Copyright (C) 2011-2026  Nick Gasson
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
#include "cov/cov-api.h"
#include "debug.h"
#include "hash.h"
#include "jit/jit-exits.h"
#include "jit/jit.h"
#include "lib.h"
#include "option.h"
#include "object.h"
#include "printf.h"
#include "psl/psl-node.h"
#include "rt/assert.h"
#include "rt/copy.h"
#include "rt/defs.h"
#include "rt/heap.h"
#include "rt/model.h"
#include "rt/random.h"
#include "rt/structs.h"
#include "rt/sva.h"
#include "thread.h"
#include "tree.h"
#include "type.h"
#include "vlog/vlog-node.h"
#include "vlog/vlog-util.h"
#include "vlog/vlog-number.h"

#include <assert.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

typedef struct _rt_callback rt_callback_t;
typedef struct _memblock memblock_t;

typedef struct _rt_callback {
   rt_event_fn_t  fn;
   void          *user;
   rt_callback_t *next;
} rt_callback_t;

typedef enum {
   EVENT_TIMEOUT,
   EVENT_DRIVER,
   EVENT_PROCESS,
   EVENT_PSEUDO,
   EVENT_STIMULUS,
} event_kind_t;

#define MEMBLOCK_ALIGN   64
#define MEMBLOCK_PAGE_SZ 0x800000
#define TRIGGER_TAB_MIN  64

#if ASAN_ENABLED
#define MEMBLOCK_REDZONE 16
#else
#define MEMBLOCK_REDZONE 0
#endif

typedef struct _memblock {
   memblock_t *chain;
   size_t      alloc;
   size_t      limit;
   uint8_t     data[];
} memblock_t;

STATIC_ASSERT(sizeof(memblock_t) <= MEMBLOCK_ALIGN);

typedef struct {
   waveform_t    *free_waveforms;
   tlab_t        *tlab;
   rt_wakeable_t *active_obj;
   rt_scope_t    *active_scope;
} __attribute__((aligned(64))) model_thread_t;

typedef void (*defer_fn_t)(rt_model_t *, void *);

typedef struct {
   defer_fn_t  fn;
   void       *arg;
} defer_task_t;

typedef struct {
   defer_task_t *tasks;
   unsigned      count;
   unsigned      max;
} deferq_t;

typedef enum {
   UPDATE_BLOCKING,
   UPDATE_NONBLOCK,
} update_kind_t;

typedef struct {
   rt_proc_t   *proc;     // Cancelled if this process resumes
   rt_scope_t  *scope;
   object_t    *where;
   unique_op_t  op;
} violation_t;

// Values of a signal before the current time step
typedef struct _rt_samples rt_samples_t;

struct _rt_samples {
   rt_samples_t *chain;
   uint8_t       values[];
};

typedef enum {
   CHECK_IDLE,
   CHECK_LATE,       // Disabled at the tick of the clock
   CHECK_RESULTS,    // Waiting for the observed region
} check_stage_t;

// A concurrent assertion
typedef struct _rt_check rt_check_t;

struct _rt_check {
   rt_check_t   *chain;
   rt_check_t   *next;       // In the same scope
   sva_prop_t   *prop;
   rt_proc_t    *proc;
   rt_scope_t   *scope;
   vlog_node_t   where;
   unsigned      flags;
   check_stage_t stage;
   bool          disabled;   // Value of the disable condition
   bool          off;        // Turned off with a system task
   bool          no_pass;
   bool          no_fail;
   bool          dead;
   int64_t       min;        // Bounds of the next node
   int64_t       max;
   unsigned      n_pass;     // Statements still to execute
   unsigned      n_fail;
   uint64_t      matches;
};

typedef struct _change change_t;

typedef struct _rt_model {
   tree_t             top;
   hash_t            *scopes;
   hash_t            *ports;      // Ports which may have an SDF delay
   rt_scope_t        *root;
   mspace_t          *mspace;
   jit_t             *jit;
   rt_nexus_t        *nexuses;
   rt_nexus_t       **nexus_tail;
   delta_cycle_t      stop_delta;
   int                iteration;
   uint64_t           now;
   uint64_t           stop_time;
   uint64_t           run_limit;
   uint64_t           trigger_epoch;
   bool               can_create_delta;
   bool               next_is_delta;
   bool               force_stop;
   bool               finish_reset;
   bool               break_request;
   bool               interrupted;
   bool               finished;
   bool               blocking_update;
   unsigned           n_signals;
   heap_t            *eventq_heap;
   ihash_t           *res_memo;
   hash_t            *switches;
   rt_watch_t        *watches;
   rt_stimulus_t     *stimuli;
   unsigned           n_stimuli;
   uint64_t           stimulus_active;
   deferq_t           procq;
   deferq_t           next_procq;
   deferq_t           driverq;
   deferq_t           next_driverq;
   deferq_t           postponedq;
   deferq_t           triggerq;
   deferq_t           inactiveq;
   deferq_t           next_inactiveq;
   deferq_t           nonblockq;
   deferq_t           skippedq;
   deferq_t           observedq;
   deferq_t           reactiveq;
   deferq_t           next_reactiveq;
   deferq_t           reinactiveq;
   unsigned           n_programs;
   deferq_t           reschedq;
   deferq_t           zeroq;
   deferq_t           combq;
   deferq_t           activeq;
   heap_t            *driving_heap;
   heap_t            *effective_heap;
   rt_callback_t     *phase_cbs[END_OF_SIMULATION + 1];
   rt_pause_fn_t      pause_fn;
   void              *pause_user;
   rt_cycle_fn_t      cycle_fn;
   void              *cycle_user;
   cover_data_t      *cover;
   nvc_rusage_t       ready_rusage;
   nvc_lock_t         memlock;
   memblock_t        *memblocks;
   model_thread_t    *threads[MAX_THREADS];
   signal_list_t      eventsigs;
   bool               shuffle;
   idle_skip_t        idle_skip;
   rt_idle_t         *recorder;   // Of the process which is running
   bool               liveness;
   rt_trigger_t     **triggertab;
   unsigned           triggertabsz;
   unsigned           ntriggers;
   uint64_t           fork_serial;
   A(rt_queue_t *)    queues;
   A(rt_handle_t)     handles;    // Objects of the process class
   rt_queue_t        *objects;    // Processes waiting for a change of objects
   uint64_t           nruns;      // Processes that ran since the last check
   uint64_t           nwaits;     // Those that only evaluated a condition
   A(violation_t)     violations; // Not reported yet
   A(uint64_t)        msgbuf;     // Message being built
   rt_message_t      *message;    // Last message received
   rt_message_t      *live;       // All messages
   rt_check_t        *checks;
   hash_t            *check_map;  // First one in each scope
   hash_t            *samples;
   rt_samples_t      *all_samples;
   bool               defer_events;
   change_t          *changes;    // By the running combinational process
   unsigned           nchanges;
   unsigned           maxchanges;
   unsigned char     *old_values;
   size_t             old_size;
   size_t             old_max;
} rt_model_t;

typedef struct {
   rt_signal_t *signal;
   uint32_t     offset;
} named_event_t;

typedef struct _change {
   rt_nexus_t *nexus;
   uint32_t    width;    // The nexus may be split later
   size_t      offset;   // Of the old value
   uint64_t    when;     // Last event before the process
} change_t;

#define FMT_VALUES_SZ   128
#define EVENT_DEFERRED  (UINT64_MAX - 1)
#define NEXUS_INDEX_MIN 8
#define TRACE_SIGNALS   1
#define WAVEFORM_CHUNK  256
#define PENDING_MIN     4
#define MAX_RANK        UINT8_MAX
#define IDLE_RETRY      64
#define PREFETCH_AHEAD  4
#define MAX_COVER_LINES 50

#define TRACE(...) do {                                 \
      if (unlikely(__trace_on))                         \
         __model_trace(get_model(), __VA_ARGS__);       \
   } while (0)

#define MODEL_ENTRY(m)                                                  \
   rt_model_t *__save __attribute__((unused, cleanup(__model_exit)));   \
   __model_entry(m, &__save);                                           \

static __thread rt_model_t *__model = NULL;

static bool __trace_on = false;

static void *source_value(rt_nexus_t *nexus, rt_source_t *src);
static void free_value(rt_nexus_t *n, rt_value_t v);
static void free_checks(rt_model_t *m);
static void report_covers(rt_model_t *m);
static rt_nexus_t *clone_nexus(rt_model_t *m, rt_nexus_t *old, int offset);
static void defer_driving_update(rt_model_t *m, rt_nexus_t *n);
static void put_driving(rt_model_t *m, rt_nexus_t *n, const void *value);
static void put_effective(rt_model_t *m, rt_nexus_t *n, const void *value);
static void update_driving(rt_model_t *m, rt_nexus_t *n, bool safe);
static void update_effective(rt_model_t *m, rt_nexus_t *n);
static bool run_trigger(rt_model_t *m, rt_trigger_t *t);
static void wakeup_all(rt_model_t *m, void **pending);
static void notify_event(rt_model_t *m, rt_nexus_t *n);
static void reset_scope(rt_model_t *m, rt_scope_t *s);
static void async_run_process(rt_model_t *m, void *arg);
static void run_armed_process(rt_model_t *m, rt_proc_t *proc);
static void async_update_property(rt_model_t *m, void *arg);
static void async_update_driver(rt_model_t *m, void *arg);
static void async_fast_driver(rt_model_t *m, void *arg);
static void async_fast_all_drivers(rt_model_t *m, void *arg);
static void async_pseudo_source(rt_model_t *m, void *arg);
static void async_transfer_signal(rt_model_t *m, void *arg);
static void async_run_trigger(rt_model_t *m, void *arg);
static void async_stimulus(rt_model_t *m, void *arg);
static void wakeup_one(rt_model_t *m, rt_wakeable_t *obj);
static void resume_waiter(rt_model_t *m, rt_queue_t *q, rt_waiter_t *w);
static void mark_messages(mspace_t *mspace, void *cookie, void *context);
static void free_process(rt_model_t *m, rt_proc_t *proc);
static void end_forked_process(rt_model_t *m, rt_proc_t *proc);
static rt_fork_t *get_fork(rt_proc_t *proc);
static void flush_reports(rt_model_t *m, rt_proc_t *proc);
static void keep_violations(rt_model_t *m, rt_proc_t *proc);
static void notify_changes(rt_model_t *m);

static int fmt_time_r(char *buf, size_t len, int64_t t, const char *sep)
{
   static const struct {
      int64_t time;
      const char *unit;
   } units[] = {
      { INT64_C(1), "fs" },
      { INT64_C(1000), "ps" },
      { INT64_C(1000000), "ns" },
      { INT64_C(1000000000), "us" },
      { INT64_C(1000000000000), "ms" },
      { 0, NULL }
   };

   int u = 0;
   while (units[u + 1].unit && (t % units[u + 1].time == 0))
      ++u;

   return checked_sprintf(buf, len, "%"PRIi64"%s%s",
                          t / units[u].time, sep, units[u].unit);
}

__attribute__((format(printf, 2, 3)))
static void __model_trace(rt_model_t *m, const char *fmt, ...)
{
   va_list ap;
   va_start(ap, fmt);

   static nvc_lock_t lock = 0;
   {
      SCOPED_LOCK(lock);

      ostream_t *os = nvc_stderr();
      if (m->iteration < 0)
         ostream_puts(os, "TRACE (init): ");
      else {
         char buf[64];
         fmt_time_r(buf, sizeof(buf), m->now, "");
         nvc_fprintf(os, "TRACE %s+%d: ", buf, m->iteration);
      }
      nvc_vfprintf(os, fmt, ap);
      ostream_puts(os, "\n");
      fflush(stderr);
   }

   va_end(ap);
}

static const char *trace_time(uint64_t value)
{
   static __thread char buf[2][32];
   static __thread int which = 0;

   which ^= 1;
   fmt_time_r(buf[which], 32, value, "");
   return buf[which];
}

static const char *trace_states(bit_mask_t *mask)
{
   static __thread text_buf_t *tb = NULL;

   if (tb == NULL)
      tb = tb_new();

   tb_rewind(tb);
   tb_append(tb, '{');

   size_t bit = -1;
   while (mask_iter(mask, &bit))
      tb_printf(tb, "%s%zd", tb_len(tb) > 1 ? "," : "", bit);

   tb_append(tb, '}');

   return tb_get(tb);
}

static const char *trace_nexus(rt_nexus_t *n)
{
   static __thread text_buf_t *tb = NULL;

   if (tb == NULL)
      tb = tb_new();

   tb_rewind(tb);

   if (is_signal_scope(n->signal->parent))
      tb_printf(tb, "%s.", istr(n->signal->parent->name));

   tb_istr(tb, tree_ident(n->signal->where));

   if (n->width * n->size < n->signal->shared.size) {
      tb_printf(tb, "[%d", n->offset);
      if (n->width > 1)
         tb_printf(tb, ":%d", n->offset + n->width - 1);
      tb_append(tb, ']');
   }

   return tb_get(tb);
}

static void model_diag_cb(diag_t *d, void *arg)
{
   rt_model_t *m = arg;

   if (m->iteration < 0)
      diag_printf(d, "(init): ");
   else  {
      char tmbuf[64];
      fmt_time_r(tmbuf, sizeof(tmbuf), m->now, "");

      diag_printf(d, "%s+%d: ", tmbuf, m->iteration);
   }
}

static void __model_entry(rt_model_t *m, rt_model_t **save)
{
   if (__model == NULL)
      diag_add_hint_fn(model_diag_cb, m);

   *save = __model;
   __model = m;
}

static void __model_exit(rt_model_t **save)
{
   rt_model_t *m = __model;
   assert(m != NULL);

   __model = *save;
   *save = NULL;

   if (__model == NULL)
      diag_remove_hint_fn(model_diag_cb, m);
}

static char *fmt_values_r(const void *values, size_t len, char *buf, size_t max)
{
   char *p = buf;
   const uint8_t *vptr = values;

   for (unsigned i = 0; i < len; i++) {
      if (buf + max - p <= 5) {
         checked_sprintf(p, buf + max - p, "...");
         break;
      }
      else
         p += checked_sprintf(p, buf + max - p, "%02x", *vptr++);
   }

   return buf;
}

static const char *fmt_nexus(rt_nexus_t *n, const void *values)
{
   static char buf[FMT_VALUES_SZ*2 + 2];
   return fmt_values_r(values, n->size * n->width, buf, sizeof(buf));
}

static const char *fmt_values(const void *values, uint32_t len)
{
   static char buf[FMT_VALUES_SZ*2 + 2];
   return fmt_values_r(values, len, buf, sizeof(buf));
}

static const char *fmt_jit_value(jit_scalar_t value, bool scalar, uint32_t len)
{
   static char buf[FMT_VALUES_SZ*2 + 2];
   if (scalar) {
      checked_sprintf(buf, sizeof(buf), "%"PRIx64, value.integer);
      return buf;
   }
   else
      return fmt_values_r(value.pointer, len, buf, sizeof(buf));
}

static model_thread_t *model_thread(rt_model_t *m)
{
#if RT_MULTITHREADED
   const int my_id = thread_id();

   if (unlikely(m->threads[my_id] == NULL))
      return (m->threads[my_id] = xcalloc(sizeof(model_thread_t)));

   return m->threads[my_id];
#else
   assert(thread_id() == 0);
   return m->threads[0];
#endif
}

__attribute__((cold, noinline))
static void deferq_grow(deferq_t *dq)
{
   dq->max = MAX(dq->max * 2, 64);
   dq->tasks = xrealloc_array(dq->tasks, dq->max, sizeof(defer_task_t));
}

static inline void deferq_do(deferq_t *dq, defer_fn_t fn, void *arg)
{
   if (unlikely(dq->count == dq->max))
      deferq_grow(dq);

   dq->tasks[dq->count++] = (defer_task_t){ fn, arg };
}

static void deferq_scan(deferq_t *dq, scan_fn_t fn, void *arg)
{
   for (int i = 0; i < dq->count; i++)
      (*fn)(dq->tasks[i].fn, dq->tasks[i].arg, arg);
}

static void deferq_shuffle(deferq_t *dq)
{
   int cur = dq->count;
   while (cur > 0) {
      const int swap = get_random() % cur--;
      const defer_task_t tmp = dq->tasks[cur];
      dq->tasks[cur] = dq->tasks[swap];
      dq->tasks[swap] = tmp;
   }
}

static void deferq_swap(deferq_t *a, deferq_t *b)
{
   deferq_t tmp = *a;
   *a = *b;
   *b = tmp;
}

static inline void prefetch_task(const defer_task_t *next,
                                 const defer_task_t *later)
{
   // Most processes in a large design only check that they are idle, which
   // needs a chain of three objects: see run_armed_process

   if (later->fn == async_run_process)
      prefetch_read(&(((rt_proc_t *)later->arg)->idle));

   if (next->fn == async_run_process) {
      rt_proc_t *proc = next->arg;
      if (proc->idle != NULL)
         prefetch_read(proc->idle);
   }
}

static void deferq_run(rt_model_t *m, deferq_t *dq)
{
   assert(m->reschedq.count == 0);

   while (dq->count > 0) {
      const defer_task_t *tasks = dq->tasks;
      const int count = dq->count;

      int i = 0;
      for (; i < count - 1; i++) {
         // Prefetch ahead the next task argument to avoid cache misses
         // when we execute it
         prefetch_read(tasks[i + 1].arg);
         if (i + PREFETCH_AHEAD < count)
            prefetch_task(&(tasks[i + 1]), &(tasks[i + PREFETCH_AHEAD]));
         (*tasks[i].fn)(m, tasks[i].arg);
      }
      for (; i < count; i++)
         (*tasks[i].fn)(m, tasks[i].arg);

      assert(dq->tasks == tasks);
      assert(dq->count == count);

      dq->count = 0;

      if (m->reschedq.count == 0)
         break;

      deferq_swap(&m->reschedq, dq);
   }
}

static void *static_alloc(rt_model_t *m, size_t size)
{
   const size_t total_bytes =
      ALIGN_UP(size + MEMBLOCK_REDZONE, MEMBLOCK_ALIGN);

   RT_LOCK(m->memlock);

   memblock_t *mb = m->memblocks;

   if (mb == NULL || mb->alloc + total_bytes > mb->limit) {
      const size_t pagesz =
         MAX(MEMBLOCK_PAGE_SZ, total_bytes + 2 * MEMBLOCK_ALIGN);

      mb = map_huge_pages(MEMBLOCK_ALIGN, pagesz);
      mb->alloc = MEMBLOCK_ALIGN;
      mb->limit = pagesz - MEMBLOCK_ALIGN;   // Allow overreading in intrinsics

      ASAN_POISON(mb->data, pagesz - sizeof(memblock_t));

      m->memblocks = mb;
   }

   assert((mb->alloc & (MEMBLOCK_ALIGN - 1)) == 0);

   void *ptr = (void *)mb + mb->alloc;
   mb->alloc += total_bytes;

   ASAN_UNPOISON(ptr, size);
   return ptr;
}

static void run_callbacks(rt_model_t *m, model_phase_t phase)
{
   rt_callback_t *list = m->phase_cbs[phase];
   m->phase_cbs[phase] = NULL;

   for (rt_callback_t *it = list, *tmp; it; it = tmp) {
      tmp = it->next;
      (*it->fn)(m, it->user);
      free(it);
   }
}

rt_model_t *model_new(jit_t *jit, cover_data_t *cover)
{
   rt_model_t *m = xcalloc(sizeof(rt_model_t));
   m->scopes      = hash_new(256);
   m->mspace      = jit_get_mspace(jit);
   m->jit         = jit;
   m->nexus_tail  = &(m->nexuses);
   m->iteration   = -1;
   m->eventq_heap = heap_new(512);
   m->res_memo    = ihash_new(128);
   m->cover       = cover;

   m->driving_heap   = heap_new(64);
   m->effective_heap = heap_new(64);

   m->can_create_delta = true;
   m->next_is_delta    = true;

   m->threads[thread_id()] = static_alloc(m, sizeof(model_thread_t));

   __trace_on = opt_get_int(OPT_RT_TRACE);

   jit_set_mark_fn(jit, mark_messages, m);

   return m;
}

rt_model_t *get_model(void)
{
   assert(__model != NULL);
   return __model;
}

rt_model_t *get_model_or_null(void)
{
   return __model;
}

static rt_wakeable_t *get_active_wakeable(void)
{
   return __model ? model_thread(__model)->active_obj : NULL;
}

rt_proc_t *get_active_proc(void)
{
   rt_wakeable_t *obj = get_active_wakeable();
   if (obj == NULL)
      return NULL;

   assert(obj->kind == W_PROC);
   return container_of(obj, rt_proc_t, wakeable);
}

rt_scope_t *get_active_scope(rt_model_t *m)
{
   return model_thread(m)->active_scope;
}

static void free_waveform(rt_model_t *m, waveform_t *w)
{
   model_thread_t *thread = model_thread(m);
   w->next = thread->free_waveforms;
   thread->free_waveforms = w;
}

static void cleanup_nexus(rt_model_t *m, rt_nexus_t *n)
{
   if (n->pending != NULL && pointer_tag(n->pending) == 0)
      free(n->pending);
}

static void cleanup_signal(rt_model_t *m, rt_signal_t *s)
{
   rt_nexus_t *n = &(s->nexus), *tmp;
   for (int i = 0; i < s->n_nexus; i++, n = tmp) {
      tmp = n->chain;
      cleanup_nexus(m, n);
   }

   free(s->index);
}

static rt_queue_t *new_queue(void)
{
   rt_queue_t *q = xcalloc(sizeof(rt_queue_t));
   q->tail = &(q->messages);
   q->last = &(q->waiters);
   return q;
}

static rt_message_t *new_message(rt_model_t *m, uint64_t tag, int nwords,
                                 const uint64_t *words)
{
   rt_message_t *msg =
      xmalloc_flex(sizeof(rt_message_t), nwords, sizeof(uint64_t));
   msg->next   = NULL;
   msg->back   = NULL;
   msg->chain  = m->live;
   msg->tag    = tag;
   msg->nwords = nwords;
   memcpy(msg->words, words, nwords * sizeof(uint64_t));

   if (m->live != NULL)
      m->live->back = msg;

   m->live = msg;
   return msg;
}

static void free_message(rt_model_t *m, rt_message_t *msg)
{
   if (msg == NULL)
      return;

   if (msg->chain != NULL)
      msg->chain->back = msg->back;

   if (msg->back != NULL)
      msg->back->chain = msg->chain;
   else
      m->live = msg->chain;

   free(msg);
}

static void mark_messages(mspace_t *mspace, void *cookie, void *context)
{
   // Messages may have the only reference to an object or a string

   rt_model_t *m = context;

   for (const rt_message_t *msg = m->live; msg; msg = msg->chain)
      mspace_user_mark(mspace, cookie, msg->words,
                       msg->nwords * sizeof(uint64_t));

   mspace_user_mark(mspace, cookie, m->msgbuf.items,
                    m->msgbuf.count * sizeof(uint64_t));
}

static void remove_waiter(rt_queue_t *q, rt_waiter_t *w)
{
   if ((*(w->link) = w->next) != NULL)
      w->next->link = w->link;
   else
      q->last = w->link;

   w->proc->fork->queue  = NULL;
   w->proc->fork->waiter = NULL;

   free(w);
}

static void free_queue(rt_model_t *m, rt_queue_t *q)
{
   for (rt_message_t *it = q->messages, *tmp; it; it = tmp) {
      tmp = it->next;
      free_message(m, it);
   }

   for (rt_waiter_t *it = q->waiters, *tmp; it; it = tmp) {
      tmp = it->next;
      free_message(m, it->message);
      free(it);
   }

   free(q);
}

static void leave_queue(rt_model_t *m, rt_proc_t *proc)
{
   // The process does not wait for the queue any more

   rt_waiter_t *w = proc->fork->waiter;
   free_message(m, w->message);
   remove_waiter(proc->fork->queue, w);
}

static void free_process(rt_model_t *m, rt_proc_t *proc)
{
   if (proc->idle != NULL) {
      free(proc->idle->updates);
      free(proc->idle);
   }

   keep_violations(m, proc);

   if (proc->fork != NULL) {
      rt_join_t *join = proc->fork->join;
      if (join != NULL && --(join->refs) == 0)
         free(join);

      for (int i = 0; i < proc->fork->children.count; i++)
         free_process(m, proc->fork->children.items[i]);
      ACLEAR(proc->fork->children);
      free_message(m, proc->fork->message);
      free(proc->fork);
   }

   mptr_free(m->mspace, &(proc->privdata));
   tlab_release(m->jit, proc->tlab);
   free(proc);
}

static void cleanup_scope(rt_model_t *m, rt_scope_t *scope)
{
   for (int i = 0; i < scope->procs.count; i++)
      free_process(m, scope->procs.items[i]);
   ACLEAR(scope->procs);

   for (int i = 0; i < scope->signals.count; i++)
      cleanup_signal(m, scope->signals.items[i]);
   ACLEAR(scope->signals);

   for (int i = 0; i < scope->aliases.count; i++)
      free(scope->aliases.items[i]);
   ACLEAR(scope->aliases);

   for (int i = 0; i < scope->properties.count; i++) {
      rt_prop_t *p = scope->properties.items[i];
      mask_free(&p->state);
      mask_free(&p->newstate);
      mptr_free(m->mspace, &(p->privdata));
      free(p);
   }
   ACLEAR(scope->properties);

   for (int i = 0; i < scope->children.count; i++)
      cleanup_scope(m, scope->children.items[i]);
   ACLEAR(scope->children);

   if (scope->hier_refs != NULL)
      free_hier_refs(scope);

   mptr_free(m->mspace, &(scope->privdata));
   free(scope);
}

void model_free(rt_model_t *m)
{
   if (opt_get_int(OPT_RT_STATS)) {
      nvc_rusage_t ru;
      nvc_rusage(&ru);

      unsigned mem = 0;
      for (memblock_t *mb = m->memblocks; mb; mb = mb->chain)
         mem += mb->alloc;

      notef("setup:%ums run:%ums user:%ums sys:%ums maxrss:%ukB static:%ukB",
            m->ready_rusage.ms, ru.ms, ru.user, ru.sys, ru.rss, mem / 1024);
   }

   while (heap_size(m->eventq_heap) > 0) {
      void *e = heap_extract_min(m->eventq_heap);
      if (pointer_tag(e) == EVENT_TIMEOUT)
         free(untag_pointer(e, rt_callback_t));
   }

   if (m->root != NULL)
      cleanup_scope(m, m->root);

   for (int i = 0; i < m->queues.count; i++)
      free_queue(m, m->queues.items[i]);
   ACLEAR(m->queues);

   for (int i = 0; i < m->handles.count; i++)
      free_queue(m, m->handles.items[i].queue);
   ACLEAR(m->handles);

   if (m->objects != NULL)
      free_queue(m, m->objects);
   ACLEAR(m->msgbuf);
   ACLEAR(m->violations);
   free_message(m, m->message);
   jit_set_mark_fn(m->jit, NULL, NULL);
   free_checks(m);

   if (m->switches != NULL)
      hash_free(m->switches);


   for (int i = 0; i < MAX_THREADS; i++) {
      model_thread_t *thread = m->threads[i];
      if (thread != NULL)
         tlab_release(m->jit, thread->tlab);
   }

   free(m->procq.tasks);
   free(m->next_procq.tasks);
   free(m->postponedq.tasks);
   free(m->triggerq.tasks);
   free(m->inactiveq.tasks);
   free(m->next_inactiveq.tasks);
   free(m->nonblockq.tasks);
   free(m->skippedq.tasks);
   free(m->observedq.tasks);
   free(m->reactiveq.tasks);
   free(m->next_reactiveq.tasks);
   free(m->reinactiveq.tasks);
   free(m->reschedq.tasks);
   free(m->zeroq.tasks);
   free(m->combq.tasks);
   free(m->activeq.tasks);
   free(m->changes);
   free(m->old_values);
   free(m->driverq.tasks);
   free(m->next_driverq.tasks);

   for (rt_watch_t *it = m->watches, *tmp; it; it = tmp) {
      tmp = it->chain_all;
      free(it);
   }

   for (int i = 0; i < ARRAY_LEN(m->phase_cbs); i++) {
      for (rt_callback_t *it = m->phase_cbs[i], *tmp; it; it = tmp) {
         tmp = it->next;
         free(it);
      }
   }

   for (memblock_t *mb = m->memblocks, *tmp; mb; mb = tmp) {
      tmp = mb->chain;
      nvc_munmap(mb, mb->limit + MEMBLOCK_ALIGN);
   }

   heap_free(m->effective_heap);
   heap_free(m->driving_heap);
   heap_free(m->eventq_heap);
   hash_free(m->scopes);

   if (m->ports != NULL)
      hash_free(m->ports);
   ihash_free(m->res_memo);
   ACLEAR(m->eventsigs);
   free(m->triggertab);
   free(m);
}

bool is_signal_scope(rt_scope_t *s)
{
   return s->kind == SCOPE_RECORD || s->kind == SCOPE_ARRAY;
}

rt_signal_t *find_signal(rt_scope_t *scope, tree_t decl, uint32_t *offset)
{
   for (int i = 0; i < scope->signals.count; i++) {
      rt_signal_t *s = scope->signals.items[i];
      if (s->where == decl && !(s->shared.flags & SIG_F_HIDDEN)) {
         if (offset != NULL)
            *offset = 0;
         return s;
      }
   }

   for (int i = 0; i < scope->aliases.count; i++) {
      if (scope->aliases.items[i]->where == decl) {
         if (offset != NULL)
            *offset = scope->aliases.items[i]->offset;
         return scope->aliases.items[i]->signal;
      }
   }

   return NULL;
}

rt_proc_t *find_proc(rt_scope_t *scope, tree_t proc)
{
   for (int i = 0; i < scope->procs.count; i++) {
      if (scope->procs.items[i]->where == proc)
         return scope->procs.items[i];
   }

   return NULL;
}

rt_scope_t *create_scope(rt_model_t *m, tree_t block, rt_scope_t *parent)
{
   if (parent == NULL) {
      assert(m->top == NULL);
      assert(tree_kind(block) == T_ELAB);

      m->top = block;

      m->root = xcalloc(sizeof(rt_scope_t));
      m->root->kind     = SCOPE_ROOT;
      m->root->where    = block;
      m->root->privdata = MPTR_INVALID;
      m->root->name     = lib_name(lib_work());

      return m->root;
   }
   else {
      rt_scope_t *s = xcalloc(sizeof(rt_scope_t));
      s->where    = block;
      s->kind     = SCOPE_INSTANCE;
      s->privdata = mptr_new(m->mspace, "block privdata");
      s->parent   = parent;
      s->name     = ident_prefix(parent->name, tree_ident(block), '.');

      APUSH(parent->children, s);

      hash_put(m->scopes, block, s);

      MODEL_ENTRY(m);

      TRACE("initialise scope %s", istr(s->name));

      model_thread_t *thread = model_thread(m);
      thread->active_scope = s;

      // The names of two Verilog scopes can be the same if one of them is
      // an escaped identifier, see elab_verilog_dotted
      tree_t hier = tree_decl(block, 0);
      assert(tree_kind(hier) == T_HIER);

      ident_t sym = s->name;
      if (tree_subkind(hier) == T_VERILOG)
         sym = tree_ident(hier);

      jit_handle_t handle = jit_lazy_compile(m->jit, sym);
      if (handle == JIT_HANDLE_INVALID)
         fatal_trace("failed to compile %s", istr(sym));

      jit_scalar_t result, context = { .pointer = NULL };
      jit_scalar_t p2 = { .integer = 0 };

      if (s->parent->kind != SCOPE_ROOT)
         context.pointer = *mptr_get(s->parent->privdata);

      tlab_t tlab = jit_null_tlab(m->jit);

      if (jit_fastcall(m->jit, handle, &result, context, p2, &tlab))
         *mptr_get(s->privdata) = result.pointer;
      else
         m->force_stop = true;

      assert(thread->active_scope == s || m->force_stop);
      thread->active_scope = NULL;
      return s;
   }
}

rt_scope_t *find_scope(rt_model_t *m, tree_t container)
{
   return hash_get(m->scopes, container);
}

rt_scope_t *root_scope(rt_model_t *m)
{
   return m->root;
}

rt_scope_t *child_scope(rt_scope_t *scope, tree_t decl)
{
   for (int i = 0; i < scope->children.count; i++) {
      rt_scope_t *s = scope->children.items[i];
      if (s->where == decl)
         return s;
   }

   return NULL;
}

rt_scope_t *child_scope_at(rt_scope_t *scope, int index)
{
   return AGET(scope->children, index);
}

const void *signal_value(rt_signal_t *s)
{
   return s->shared.data;
}

const void *signal_last_value(rt_signal_t *s)
{
   return s->shared.data + s->shared.size;
}

uint8_t signal_size(rt_signal_t *s)
{
   return s->nexus.size;
}

uint32_t signal_width(rt_signal_t *s)
{
   return s->shared.size / s->nexus.size;
}

size_t signal_expand(rt_signal_t *s, uint64_t *buf, size_t max)
{
   const size_t total = s->shared.size / s->nexus.size;

#define SIGNAL_READ_EXPAND_U64(type) do {                               \
      const type *sp = (type *)s->shared.data;                          \
      for (int i = 0; i < max && i < total; i++)                        \
         buf[i] = sp[i];                                                \
   } while (0)

   FOR_ALL_SIZES(s->nexus.size, SIGNAL_READ_EXPAND_U64);

   return total;
}

static inline void set_pending(rt_wakeable_t *wake)
{
   assert(!wake->pending);
   assert(!wake->delayed);
   wake->pending = true;
}

static void deltaq_insert_proc(rt_model_t *m, uint64_t delta, rt_proc_t *proc)
{
   if (delta == 0) {
      set_pending(&proc->wakeable);
      deferq_do(&m->procq, async_run_process, proc);
      m->next_is_delta = true;
   }
   else {
      assert(!proc->wakeable.delayed);
      proc->wakeable.delayed = true;

      void *e = tag_pointer(proc, EVENT_PROCESS);
      heap_insert(m->eventq_heap, m->now + delta, e);
   }
}

static void deltaq_insert_driver(rt_model_t *m, uint64_t delta,
                                 rt_source_t *source)
{
   if (delta == 0) {
      deferq_do(&m->driverq, async_update_driver, source);
      m->next_is_delta = true;
   }
   else {
      void *e = tag_pointer(source, EVENT_DRIVER);
      heap_insert(m->eventq_heap, m->now + delta, e);
   }
}

static void deltaq_insert_pseudo_source(rt_model_t *m, uint64_t delta,
                                        rt_source_t *src)
{
   if (delta == 0) {
      deferq_do(&m->driverq, async_pseudo_source, src);
      m->next_is_delta = true;
   }
   else {
      void *e = tag_pointer(src, EVENT_PSEUDO);
      heap_insert(m->eventq_heap, m->now + delta, e);
   }
}

static bool is_final_proc(rt_proc_t *proc)
{
   return tree_kind(proc->where) == T_VERILOG
      && vlog_kind(tree_vlog(proc->where)) == V_FINAL;
}

static bool is_comb_proc(rt_proc_t *proc)
{
   if (tree_kind(proc->where) != T_VERILOG)
      return false;

   vlog_node_t v = tree_vlog(proc->where);
   if (vlog_kind(v) != V_ALWAYS)
      return false;

   const vlog_always_kind_t kind = vlog_subkind(v);
   return kind == V_ALWAYS_COMB || kind == V_ALWAYS_LATCH;
}

static bool is_active_proc(rt_proc_t *proc)
{
   // False for a procedure of combinational logic which starts to wait
   // for a change of any of its inputs

   if (tree_kind(proc->where) != T_VERILOG)
      return false;

   vlog_node_t v = tree_vlog(proc->where);
   switch (vlog_kind(v)) {
   case V_INITIAL:
      return !vlog_is_virtual_init(v);
   case V_ALWAYS:
      {
         if (vlog_stmts(v) == 0)
            return true;

         vlog_node_t timing = vlog_stmt(v, 0);
         if (vlog_kind(timing) != V_TIMING)
            return true;

         vlog_node_t ctrl = vlog_value(timing);
         if (vlog_kind(ctrl) != V_EVENT_CONTROL)
            return true;

         const int nparams = vlog_params(ctrl);
         for (int i = 0; i < nparams; i++) {
            vlog_node_t e = vlog_param(ctrl, i);
            if (vlog_kind(e) == V_EVENT && vlog_subkind(e) != V_EVENT_LEVEL)
               return true;
         }

         return false;
      }
   default:
      return false;
   }
}

static bool is_follow_proc(rt_proc_t *proc)
{
   // True for the process added by vlog_simp which updates the target of
   // a force or a procedural continuous assignment
   if (tree_kind(proc->where) != T_VERILOG)
      return false;

   vlog_node_t v = tree_vlog(proc->where);
   if (vlog_kind(v) != V_ALWAYS || vlog_stmts(v) != 1)
      return false;

   vlog_node_t timing = vlog_stmt(v, 0);
   if (vlog_kind(timing) != V_TIMING || vlog_stmts(timing) != 1)
      return false;

   vlog_node_t force = vlog_stmt(timing, 0);
   return vlog_kind(force) == V_FORCE && vlog_ival(force) < 0;
}

static void reset_process(rt_model_t *m, rt_proc_t *proc)
{
   TRACE("reset process %s", istr(proc->name));

   assert(proc->tlab == NULL);
   assert(model_thread(m)->tlab == NULL);   // Not used during reset

   model_thread_t *thread = model_thread(m);
   thread->active_obj = &(proc->wakeable);
   thread->active_scope = proc->scope;

   if (proc->closure.args[0].pointer == NULL)
      proc->closure.args[0].pointer = *mptr_get(proc->scope->privdata);

   jit_scalar_t state = { .pointer = NULL }, result;

   tlab_t tlab = jit_null_tlab(m->jit);

   if (jit_call_closure(m->jit, &proc->closure, &result, state, &tlab))
      *mptr_get(proc->privdata) = result.pointer;
   else
      m->force_stop = true;

   thread->active_obj = NULL;
   thread->active_scope = NULL;

   if (is_final_proc(proc))
      return;   // Run by model_finish

   // Schedule the process to run immediately
   deferq_t *dq = &m->procq;
   if (proc->wakeable.comb)
      dq = &m->combq;   // After the other procedures have started
   else if (proc->wakeable.reschedule || is_follow_proc(proc))
      dq = &m->reschedq;
   else if (proc->wakeable.reactive)
      dq = &m->reactiveq;
   else if (is_active_proc(proc))
      dq = &m->activeq;   // Combinational logic waits for the changes

   deferq_do(dq, async_run_process, proc);
   set_pending(&proc->wakeable);
}

static void reset_property(rt_model_t *m, rt_prop_t *prop)
{
   TRACE("reset property %s", istr(prop->name));

   assert(model_thread(m)->tlab == NULL);   // Not used during reset

   model_thread_t *thread = model_thread(m);
   thread->active_obj = &(prop->wakeable);
   thread->active_scope = prop->scope;

   tlab_t tlab = jit_null_tlab(m->jit);

   jit_scalar_t args[] = {
      { .pointer = NULL },
      { .pointer = *mptr_get(prop->scope->privdata) },
      { .integer = -1 },
   }, results[2];

   if (jit_vfastcall(m->jit, prop->handle, args, ARRAY_LEN(args),
                     results, ARRAY_LEN(results), &tlab))
      *mptr_get(prop->privdata) = results[0].pointer;
   else
      m->force_stop = true;

   TRACE("needs %"PRIi64" state bits", results[1].integer);

   mask_init(&prop->state, results[1].integer);
   mask_init(&prop->newstate, results[1].integer);

   mask_set(&prop->state, 0);
   mask_set(&prop->state, results[1].integer - 1);   // Update prev() variables

   thread->active_obj = NULL;
   thread->active_scope = NULL;
}

__attribute__((cold, noinline))
static void debug_process(rt_model_t *m, rt_proc_t *proc)
{
   // The code of this process does not contain its first statement as the
   // kernel executes that itself so a debugger has to be told about it
   assert(tree_kind(proc->where) == T_PROCESS);

   model_thread_t *thread = model_thread(m);

   thread->active_obj = &(proc->wakeable);
   thread->active_scope = proc->scope;

   jit_scalar_t state = {
      .pointer = *mptr_get(proc->privdata) ?: (void *)-1
   };

   if (!jit_debug_closure(m->jit, &proc->closure, state, thread->tlab,
                          tree_loc(tree_stmt(proc->where, 0))))
      m->force_stop = true;

   thread->active_obj = NULL;
   thread->active_scope = NULL;
}

static void cancel_violations(rt_model_t *m, rt_proc_t *proc)
{
   // The statements are evaluated again after the process resumes so any
   // violation was a glitch: see 1800-2023 section 12.4.2.1

   unsigned wptr = 0;
   for (unsigned i = 0; i < m->violations.count; i++) {
      if (m->violations.items[i].proc != proc)
         m->violations.items[wptr++] = m->violations.items[i];
   }

   ATRIM(m->violations, wptr);
}

static void keep_violations(rt_model_t *m, rt_proc_t *proc)
{
   for (unsigned i = 0; i < m->violations.count; i++) {
      if (m->violations.items[i].proc == proc)
         m->violations.items[i].proc = NULL;
   }
}

static void async_report_violations(rt_model_t *m, void *arg)
{
   for (unsigned i = 0; i < m->violations.count; i++) {
      const violation_t *v = &(m->violations.items[i]);

      vlog_node_t check = vlog_from_object(v->where);
      const bool priority = vlog_subkind(check) == V_ASSERT_PRIORITY;
      const char *name = istr(vlog_ident(check));

      LOCAL_TEXT_BUF tb = tb_new();
      get_instance_name(v->scope, tb);

      diag_t *d = diag_new(DIAG_WARN, &(v->where->loc));
      if (v->op == UNIQUE_OVERLAP)
         diag_printf(d, "more than one branch of the unique %s matches", name);
      else
         diag_printf(d, "no branch of the %s %s matches",
                     priority ? "priority" : "unique", name);
      diag_printf(d, " in instance %s at %s:%d", tb_get(tb),
                  loc_file_str(&(v->where->loc)), v->where->loc.first_line);
      diag_show_source(d, false);

      emit_vhdl_diag(d, SEVERITY_WARNING);
   }

   ATRIM(m->violations, 0);
}

static void run_process(rt_model_t *m, rt_proc_t *proc)
{
   TRACE("run %sprocess %s", *mptr_get(proc->privdata) ? "" :  "stateless ",
         istr(proc->name));

   rt_wakeable_t *obj = &(proc->wakeable);

   if (unlikely(proc->fork != NULL))
      flush_reports(m, proc);

   if (unlikely(m->violations.count > 0))
      cancel_violations(m, proc);

   if (unlikely(obj->resumed))
      obj->resumed = false;   // Not woken by the trigger
   else if (obj->trigger != NULL) {
      if (unlikely(jit_debug_hooks > 0))
         debug_process(m, proc);

      if (!run_trigger(m, obj->trigger))
         return;   // Filtered
   }

   model_thread_t *thread = model_thread(m);
   assert(thread->tlab != NULL);
   assert(thread->tlab->alloc == 0);

   thread->active_obj = obj;
   thread->active_scope = proc->scope;

   m->nruns++;
   m->defer_events = obj->comb;

   // Stateless processes have NULL privdata so pass a dummy pointer
   // value in so it can be distinguished from a reset
   jit_scalar_t state = {
      .pointer = *mptr_get(proc->privdata) ?: (void *)-1
   };
   jit_scalar_t result;

   if (!jit_call_closure(m->jit, &proc->closure, &result, state,
                         proc->tlab ?: thread->tlab))
      m->force_stop = true;

   if (m->defer_events)
      notify_changes(m);

   if (proc->tlab != NULL && result.pointer == NULL) {
      tlab_release(m->jit, proc->tlab);
      proc->tlab = NULL;
   }
   else if (proc->tlab == NULL && result.pointer != NULL) {
      TRACE("claiming TLAB for private use (used %u/%u)",
            thread->tlab->alloc, thread->tlab->limit);
      proc->tlab = thread->tlab;
      thread->tlab = tlab_acquire(m->jit);
   }
   else if (proc->tlab == NULL)
      tlab_reset(thread->tlab);   // All data inside the TLAB is dead

   thread->active_obj = NULL;
   thread->active_scope = NULL;

   if (unlikely(proc->fork != NULL))
      end_forked_process(m, proc);
}

static void reset_scope(rt_model_t *m, rt_scope_t *s)
{
   for (int i = 0; i < s->children.count; i++)
      reset_scope(m, s->children.items[i]);

   for (int i = 0; i < s->procs.count; i++)
      reset_process(m, s->procs.items[i]);

   for (int i = 0; i < s->properties.count; i++)
      reset_property(m, s->properties.items[i]);
}

static res_memo_t *memo_resolution_fn(rt_model_t *m, rt_signal_t *signal,
                                      ffi_closure_t *closure, int32_t nlits,
                                      res_flags_t flags)
{
   // Optimise some common resolution functions by memoising them

   res_memo_t *memo = ihash_get(m->res_memo, closure->handle);
   if (memo != NULL)
      return memo;

   memo = static_alloc(m, sizeof(res_memo_t));
   memo->flags = flags;

   assert(closure->nargs == 1);
   ffi_copy_closure(&memo->closure, closure);

   ihash_put(m->res_memo, memo->closure.handle, memo);

   if (nlits == 0 || nlits > 16)
      return memo;

   const vhdl_severity_t old_severity = set_exit_severity(SEVERITY_NOTE);

   jit_set_silent(m->jit, true);

   // Memoise the function for all two value cases

   for (int i = 0; i < nlits; i++) {
      for (int j = 0; j < nlits; j++) {
         int8_t args[2] = { i, j };
         jit_scalar_t result;
         if (jit_try_call(m->jit, memo->closure.handle, &result,
                          memo->closure.args[0], args, 2)) {
            assert(result.integer < nlits && result.integer >= 0);
            memo->tab2[i][j] = result.integer;
         }
      }
   }

   // Memoise the function for all single value cases and determine if the
   // function behaves like the identity function

   bool identity = true;
   for (int i = 0; i < nlits; i++) {
      int8_t args[1] = { i };
      jit_scalar_t result;
      if (jit_try_call(m->jit, memo->closure.handle, &result,
                       memo->closure.args[0], args, 1)) {
         memo->tab1[i] = result.integer;
         identity = identity && (memo->tab1[i] == i);
      }
   }

   if (model_exit_status(m) == 0) {
      memo->flags |= R_MEMO;
      if (identity)
         memo->flags |= R_IDENT;
   }

   TRACE("memoised resolution function %pi for type %pT",
         jit_get_name(m->jit, closure->handle), tree_type(signal->where));

   jit_set_silent(m->jit, false);
   jit_reset_exit_status(m->jit);

   set_exit_severity(old_severity);

   return memo;
}

static inline void *nexus_effective(rt_nexus_t *n)
{
   return n->signal->shared.data + n->offset;
}

static inline void *nexus_last_value(rt_nexus_t *n)
{
   return n->signal->shared.data + n->offset + n->signal->shared.size;
}

static inline void *nexus_driving(rt_nexus_t *n)
{
   assert(n->flags & NET_F_EFFECTIVE);
   return n->signal->shared.data + n->offset + 2*n->signal->shared.size;
}

static inline void *nexus_initial(rt_nexus_t *n)
{
   assert(n->flags & NET_F_HAS_INITIAL);
   return n->signal->shared.data + n->offset + 2*n->signal->shared.size;
}

static rt_value_t alloc_value(rt_model_t *m, rt_nexus_t *n)
{
   rt_value_t result = {};

   const size_t valuesz = n->size * n->width;
   if (valuesz > sizeof(rt_value_t)) {
      if (n->free_value != NULL) {
         result.ext = n->free_value;
         n->free_value = *(void **)result.ext;
      }
      else
         result.ext = static_alloc(m, valuesz);
   }

   return result;
}

static void free_value(rt_nexus_t *n, rt_value_t v)
{
   const size_t valuesz = n->width * n->size;
   if (valuesz > sizeof(rt_value_t) && v.ext != NULL) {
      *(void **)v.ext = n->free_value;
      n->free_value = v.ext;
   }
}

static inline uint8_t *value_ptr(rt_nexus_t *n, rt_value_t *v)
{
   const size_t valuesz = n->width * n->size;
   if (valuesz <= sizeof(rt_value_t))
      return v->bytes;
   else
      return v->ext;
}

static void copy_value_ptr(rt_nexus_t *n, rt_value_t *v, const void *p)
{
   const size_t valuesz = n->width * n->size;
   if (valuesz <= sizeof(rt_value_t)) {
#if ASAN_ENABLED
      memcpy(v->bytes, p, valuesz);
#else
      v->qword = unaligned_load(p, uint64_t);
#endif
   }
   else
      memcpy(v->ext, p, valuesz);
}

static inline bool cmp_values(rt_nexus_t *n, rt_value_t a, rt_value_t b)
{
   const size_t valuesz = n->width * n->size;
   if (valuesz <= sizeof(rt_value_t))
      return cmp_bytes(a.bytes, b.bytes, valuesz);   // Rest is undefined
   else
      return cmp_bytes(a.ext, b.ext, valuesz);
}

static inline bool is_null_transaction(const waveform_t *w)
{
   return (int64_t)w->when < 0;
}

static inline uint64_t transaction_time(const waveform_t *w)
{
   // The time of a null transaction is complemented so it can be told
   // apart from the others even at time zero
   return is_null_transaction(w) ? ~w->when : w->when;
}

static bool same_transaction(rt_nexus_t *n, const waveform_t *a,
                             const waveform_t *b)
{
   if (is_null_transaction(a) || is_null_transaction(b))
      return is_null_transaction(a) && is_null_transaction(b);
   else
      return cmp_values(n, a->value, b->value);
}

static inline bool is_pseudo_source(source_kind_t kind)
{
   return kind == SOURCE_FORCING || kind == SOURCE_ASSIGN
      || kind == SOURCE_DEPOSIT;
}

static void check_multiple_sources(rt_nexus_t *n, source_kind_t kind)
{
   if (n->signal->resolution != NULL || is_pseudo_source(kind))
      return;

   diag_t *d;
   if (is_signal_scope(n->signal->parent)) {
      rt_scope_t *root = n->signal->parent;
      for (; is_signal_scope(root->parent); root = root->parent);

      d = diag_new(DIAG_FATAL, tree_loc(root->where));
      diag_printf(d, "element %pI of signal %pI has multiple sources",
                  tree_ident(n->signal->where), tree_ident(root->where));
      diag_hint(d, tree_loc(n->signal->where), "element %pI declared here",
                tree_ident(n->signal->where));
      diag_hint(d, tree_loc(root->where), "composite signal %pI declared with "
                "unresolved type %pT", tree_ident(root->where),
                tree_type(root->where));
   }
   else if (tree_kind(n->signal->where) == T_VERILOG) {
      d = diag_new(DIAG_FATAL, tree_loc(n->signal->where));
      diag_printf(d, "variable %pI has multiple sources",
                  tree_ident(n->signal->where));
      diag_hint(d, tree_loc(n->signal->where), "variable %pI declared here",
                tree_ident(n->signal->where));
   }
   else {
      d = diag_new(DIAG_FATAL, tree_loc(n->signal->where));
      diag_printf(d, "unresolved signal %pI has multiple sources",
                  tree_ident(n->signal->where));
      diag_hint(d, tree_loc(n->signal->where), "signal %pI declared with "
                "unresolved type %pT", tree_ident(n->signal->where),
                tree_type(n->signal->where));
   }

   if (n->sources.tag == SOURCE_DRIVER) {
      const rt_proc_t *p = n->sources.u.driver.proc;
      diag_hint(d, tree_loc(p->where), "driven by process %s", istr(p->name));
   }
   else if (n->sources.tag == SOURCE_PORT) {
      const rt_signal_t *s = n->sources.u.port.input->signal;
      tree_t where = s->where;
      if (is_signal_scope(s->parent)) {
         for (rt_scope_t *it = s->parent; is_signal_scope(it); it = it->parent)
            where = it->where;
      }

      if (tree_kind(where) == T_PORT_DECL)
         diag_hint(d, tree_loc(where), "connected to %s port %s",
                   port_mode_str(tree_subkind(where)), istr(tree_ident(where)));
      else
         diag_hint(d, tree_loc(where), "connected to signal %s",
                   istr(tree_ident(where)));
   }

   if (kind == SOURCE_DRIVER) {
      const rt_proc_t *p = get_active_proc();
      diag_hint(d, tree_loc(p->where), "driven by process %s", istr(p->name));
   }

   diag_emit(d);
   jit_abort_with_status(EXIT_FAILURE);
}

static rt_source_t *add_source(rt_model_t *m, rt_nexus_t *n, source_kind_t kind)
{
   rt_source_t *src = NULL;
   if (n->n_sources == 0)
      src = &(n->sources);
   else {
      check_multiple_sources(n, kind);

      rt_source_t **p;
      for (p = &(n->sources.chain_input); *p; p = &((*p)->chain_input))
         ;
      *p = src = static_alloc(m, sizeof(rt_source_t));
   }

   // The only interesting values of n_sources are 0, 1, and 2
   if (n->n_sources < UINT8_MAX)
      n->n_sources++;

   if (n->n_sources > 1)
      n->flags &= ~NET_F_FAST_DRIVER;

   src->chain_input  = NULL;
   src->chain_output = NULL;
   src->tag          = kind;
   src->disconnected = 0;
   src->fastqueued   = 0;
   src->sigqueued    = 0;

   switch (kind) {
   case SOURCE_DRIVER:
      {
         src->u.driver.proc  = NULL;
         src->u.driver.nexus = n;

         waveform_t *w0 = &(src->u.driver.waveforms);
         w0->when  = TIME_HIGH;
         w0->next  = NULL;
      }
      break;

   case SOURCE_PORT:
      src->u.port.input  = NULL;
      src->u.port.output = n;
      break;

   case SOURCE_DEPOSIT:
   case SOURCE_FORCING:
   case SOURCE_ASSIGN:
      src->disconnected = 1;   // Has no value until the update happens
      src->u.pseudo.nexus = n;
      src->u.pseudo.waveforms.when  = TIME_HIGH;
      src->u.pseudo.waveforms.next  = NULL;
      src->u.pseudo.waveforms.value = alloc_value(m, n);
      break;

   case SOURCE_ACTIVE:
      should_not_reach_here();
   }

   return src;
}

static inline int map_index(rt_index_t *index, unsigned offset)
{
   if (likely(index->how >= 0))
      return offset >> index->how;
   else
      return offset / -(index->how);
}

static inline int unmap_index(rt_index_t *index, unsigned key)
{
   if (likely(index->how >= 0))
      return key << index->how;
   else
      return key * -(index->how);
}

static inline bool index_valid(rt_index_t *index, unsigned offset)
{
   if (likely(index->how >= 0))
      return (offset >> index->how) << index->how == offset;
   else
      return offset % -(index->how) == 0;
}

static void put_index(rt_index_t *index, int key, rt_nexus_t *n)
{
   index->nexus[key] = n;

   for (int i = 0; i < INDEX_LEVELS; i++, key >>= 6)
      index->used[i][key >> 6] |= UINT64_C(1) << (key & 63);
}

static int last_index(rt_index_t *index, int key)
{
   // Last entry in use which is not after this one or minus one

   for (int i = 0; i < INDEX_LEVELS; i++) {
      const uint64_t before = ~UINT64_C(0) >> (63 - (key & 63));
      uint64_t word = index->used[i][key >> 6] & before;

      if (i == INDEX_LEVELS - 1) {
         while (word == 0 && key >= 64) {
            key = (key & ~63) - 1;
            word = index->used[i][key >> 6];
         }
      }

      if (word != 0) {
         key = (key & ~63) | (63 - __builtin_clzll(word));
         while (i-- > 0)
            key = key << 6 | (63 - __builtin_clzll(index->used[i][key]));

         return key;
      }

      if ((key >>= 6) == 0)
         return -1;

      key--;
   }

   return -1;
}

static void build_index(rt_signal_t *signal)
{
   const unsigned signal_w = signal->shared.size / signal->nexus.size;

   int shift = INT_MAX, gcd = 0;
   rt_nexus_t *n = &(signal->nexus);
   for (int i = 0, offset = 0; i < signal->n_nexus;
        i++, offset += n->width, n = n->chain) {
      if (offset > 0) {
         const int tzc = __builtin_ctz(offset);
         shift = MIN(shift, tzc);
      }

      // Compute greatest common divisor
      for (int b = offset; b > 0;) {
         int temp = b;
         b = gcd % b;
         gcd = temp;
      }
   }

   const int how = gcd > 1 && gcd > (1 << shift) && gcd > 1 ? -gcd : shift;
   const int count =
      how < 0 ? (signal_w - how - 1) / -how : (signal_w >> shift) + 1;

   TRACE("create index for signal %pi how=%d count=%d",
         tree_ident(signal->where), how, count);

   size_t nwords[INDEX_LEVELS], total = 0;
   for (int i = 0, n = count; i < INDEX_LEVELS; i++) {
      n = (n + 63) / 64;
      total += (nwords[i] = n);
   }

   // The masks follow the array of nexuses
   STATIC_ASSERT(sizeof(uint64_t) == sizeof(rt_nexus_t *));
   rt_index_t *index = xcalloc_flex(sizeof(rt_index_t), count + total,
                                    sizeof(uint64_t));
   index->how = how;

   uint64_t *masks = (uint64_t *)(index->nexus + count);
   for (int i = 0; i < INDEX_LEVELS; masks += nwords[i++])
      index->used[i] = masks;

   n = &(signal->nexus);
   for (int i = 0, offset = 0; i < signal->n_nexus;
        i++, offset += n->width, n = n->chain) {
      put_index(index, map_index(index, offset), n);
   }

   free(signal->index);
   signal->index = index;
}

static void update_index(rt_signal_t *s, rt_nexus_t *n)
{
   const unsigned offset = n->offset / n->size;

   if (!index_valid(s->index, offset)) {
      TRACE("rebuild index for %pi offset=%d how=%d",
            tree_ident(s->where), offset, s->index->how);
      build_index(s);
      assert(s->index->nexus[map_index(s->index, offset)] == n);
   }
   else {
      const int elt = map_index(s->index, offset);
      assert(s->index->nexus[elt] == NULL);
      put_index(s->index, elt, n);
   }
}

static inline void set_slow_flag(rt_nexus_t *n, net_flags_t flag)
{
   // An assignment of the current value may have an effect from now on:
   // the generated code must not skip it
   n->flags |= flag;
   n->signal->shared.flags |= SIG_F_SLOW_DEPOSIT;
}

static rt_nexus_t *lookup_index(rt_signal_t *s, int *offset)
{
   if (likely(offset == 0 || s->index == NULL))
      return &(s->nexus);
   else if (!index_valid(s->index, *offset)) {
      TRACE("invalid index for %pi offset=%d how=%d", tree_ident(s->where),
            *offset, s->index->how);
      free(s->index);
      s->index = NULL;
      return &(s->nexus);
   }
   else {
      const int key = map_index(s->index, *offset);
      const int k = s->index->nexus[key] ? key : last_index(s->index, key);
      if (k < 0)
         return &(s->nexus);

      *offset = unmap_index(s->index, key - k);
      return s->index->nexus[k];
   }
}

static waveform_t *alloc_waveform(rt_model_t *m)
{
   model_thread_t *thread = model_thread(m);

   if (thread->free_waveforms == NULL) {
      // Ensure waveforms are always within one cache line
      STATIC_ASSERT(sizeof(waveform_t) <= 32);
      char *mem = static_alloc(m, WAVEFORM_CHUNK * 32);
      for (int i = 1; i < WAVEFORM_CHUNK; i++)
         free_waveform(m, (waveform_t *)(mem + i*32));

      return (waveform_t *)mem;
   }
   else {
      waveform_t *w = thread->free_waveforms;
      thread->free_waveforms = w->next;
      prefetch_write(w->next);
      w->next = NULL;
      return w;
   }
}

static void split_value(rt_nexus_t *nexus, rt_value_t *v_new,
                        rt_value_t *v_old, int offset)
{
   const int split = offset * nexus->size;
   const int oldsz = (offset + nexus->width) * nexus->size;
   const int newsz = nexus->width * nexus->size;

   if (split > sizeof(rt_value_t) && newsz > sizeof(rt_value_t)) {
      // Split the external memory with no copying
      v_new->ext = (char *)v_old->ext + split;
   }
   else if (newsz > sizeof(rt_value_t)) {
      // Wasting up to eight bytes at the start of the the old waveform
      char *ext = v_old->ext;
      v_old->qword = *(uint64_t *)ext;
      v_new->ext = ext + split;
   }
   else if (split > sizeof(rt_value_t)) {
      // Wasting up to eight bytes at the end of the the old waveform
      memcpy(v_new->bytes, v_old->ext + split, newsz);
   }
   else if (oldsz > sizeof(rt_value_t)) {
      // The memory backing this waveform is lost now but this can only
      // happen a bounded number of times as nexuses only ever shrink
      char *ext = v_old->ext;
      memcpy(v_new->bytes, ext + split, newsz);
      v_old->qword = *(uint64_t *)ext;
   }
   else {
      // This trick with shifting probably only works on little-endian
      // systems
      v_new->qword = v_old->qword >> (split * 8);
   }
}

static void clone_source(rt_model_t *m, rt_nexus_t *nexus,
                         rt_source_t *old, int offset)
{
   rt_source_t *new = add_source(m, nexus, old->tag);
   new->disconnected = old->disconnected;

   switch (old->tag) {
   case SOURCE_PORT:
      {
         new->u.port.input = old->u.port.input;

         if (old->u.port.input->width == offset)
            new->u.port.input = old->u.port.input->chain;  // Cycle breaking
         else {
            RT_LOCK(old->u.port.input->signal->lock);
            rt_nexus_t *n = clone_nexus(m, old->u.port.input, offset);
            new->u.port.input = n;
         }
         assert(new->u.port.input->width == nexus->width);
      }
      break;

   case SOURCE_DRIVER:
      {
         new->u.driver.proc = old->u.driver.proc;

         // Current transaction
         waveform_t *w_new = &(new->u.driver.waveforms);
         waveform_t *w_old = &(old->u.driver.waveforms);
         w_new->when = w_old->when;
         w_new->next = NULL;

         if (is_null_transaction(w_old))
            w_new->value.qword = 0;
         else
            split_value(nexus, &w_new->value, &w_old->value, offset);

         // Pending fast driver update
         if ((nexus->flags & NET_F_FAST_DRIVER) && old->fastqueued) {
            rt_nexus_t *n0 = &(nexus->signal->nexus);
            if (!n0->sources.sigqueued)
               deferq_do(&m->driverq, async_fast_driver, new);
            new->fastqueued = 1;
         }

         new->was_active = old->was_active;

         // Future transactions
         for (w_old = w_old->next; w_old; w_old = w_old->next) {
            w_new = (w_new->next = alloc_waveform(m));
            w_new->when = w_old->when;
            w_new->next = NULL;

            if (is_null_transaction(w_old))
               w_new->value.qword = 0;
            else
               split_value(nexus, &w_new->value, &w_old->value, offset);

            const uint64_t when = transaction_time(w_old);
            assert(when >= m->now);
            deltaq_insert_driver(m, when - m->now, new);
         }
      }
      break;

   case SOURCE_FORCING:
   case SOURCE_ASSIGN:
   case SOURCE_DEPOSIT:
      {
         new->u.pseudo.context = old->u.pseudo.context;
         new->site = old->site;

         waveform_t *w_new = &(new->u.pseudo.waveforms);
         waveform_t *w_old = &(old->u.pseudo.waveforms);
         w_new->when = w_old->when;
         w_new->next = NULL;

         split_value(nexus, &w_new->value, &w_old->value, offset);

         // Future transactions
         for (w_old = w_old->next; w_old; w_old = w_old->next) {
            w_new = (w_new->next = alloc_waveform(m));
            w_new->when = w_old->when;
            w_new->next = NULL;

            split_value(nexus, &w_new->value, &w_old->value, offset);

            assert(w_old->when >= m->now);
            if (new->tag == SOURCE_DEPOSIT && w_new->when == m->now)
               deferq_do(&m->nonblockq, async_pseudo_source, new);
            else
               deltaq_insert_pseudo_source(m, w_new->when - m->now, new);
         }
      }
      break;

   case SOURCE_ACTIVE:
      break;
   }
}

static void mark_inputs(rt_nexus_t *n)
{
   // The processes which use this nexus must run after the next event

   if (n->pending == NULL)
      return;
   else if (pointer_tag(n->pending) == 1) {
      rt_wakeable_t *obj = untag_pointer(n->pending, rt_wakeable_t);
      if (obj->kind == W_INPUT)
         obj->pending = true;
   }
   else {
      rt_pending_t *p = untag_pointer(n->pending, rt_pending_t);
      for (int i = 0; i < p->count; i++) {
         if (p->wake[i] != NULL && p->wake[i]->kind == W_INPUT)
            p->wake[i]->pending = true;
      }
   }
}

static rt_nexus_t *clone_nexus(rt_model_t *m, rt_nexus_t *old, int offset)
{
   assert(offset < old->width);

   rt_signal_t *signal = old->signal;
   MULTITHREADED_ONLY(assert_lock_held(&signal->lock));
   signal->n_nexus++;

   if (signal->n_nexus == 2 && (old->flags & NET_F_FAST_DRIVER))
      signal->shared.flags |= NET_F_FAST_DRIVER;

   rt_nexus_t *new = static_alloc(m, sizeof(rt_nexus_t));
   new->width        = old->width - offset;
   new->size         = old->size;
   new->signal       = signal;
   new->offset       = old->offset + offset * old->size;
   new->chain        = old->chain;
   new->flags        = old->flags;
   new->active_delta = old->active_delta;
   new->event_delta  = old->event_delta;
   new->last_event   = old->last_event;
   new->rank         = old->rank;

   old->chain = new;
   old->width = offset;

   if (new->flags & NET_F_SKIPPED)
      deferq_do(&m->skippedq, NULL, new);

   mark_inputs(old);   // The list of updates only has the first part

   if (old->pending == NULL)
      new->pending = NULL;
   else if (pointer_tag(old->pending) == 1)
      new->pending = old->pending;
   else {
      rt_pending_t *old_p = untag_pointer(old->pending, rt_pending_t);
      rt_pending_t *new_p = xmalloc_flex(sizeof(rt_pending_t), old_p->count,
                                         sizeof(rt_wakeable_t *));

      new_p->count = new_p->max = old_p->count;

      for (int i = 0; i < old_p->count; i++)
         new_p->wake[i] = old_p->wake[i];

      new->pending = tag_pointer(new_p, 0);
   }

   if (new->chain == NULL)
      m->nexus_tail = &(new->chain);

   if (old->n_sources > 0) {
      for (rt_source_t *it = &(old->sources); it; it = it->chain_input)
         clone_source(m, new, it, offset);
   }

   for (rt_source_t *old_o = old->outputs; old_o; old_o = old_o->chain_output) {
      switch (old_o->tag) {
      case SOURCE_PORT:
         {
            rt_nexus_t *out_n;
            if (old_o->u.port.output->width == offset)
               out_n = old_o->u.port.output->chain;   // Cycle breaking
            else {
               RT_LOCK(old_o->u.port.output->signal->lock);
               out_n = clone_nexus(m, old_o->u.port.output, offset);
            }

            for (rt_source_t *s = &(out_n->sources); s; s = s->chain_input) {
               if (s->tag != old_o->tag)
                  continue;
               else if (s->u.port.input == new || s->u.port.input == old) {
                  s->u.port.input = new;
                  s->chain_output = new->outputs;
                  new->outputs = s;
                  break;
               }
            }
         }
         break;

      case SOURCE_ACTIVE:
         {
            rt_source_t *src = static_alloc(m, sizeof(rt_source_t));
            src->tag          = SOURCE_ACTIVE;
            src->chain_output = new->outputs;
            src->u.wakeable   = old_o->u.wakeable;

            new->outputs = src;
         }
         break;

      default:
         should_not_reach_here();
      }
   }

   if (signal->index == NULL && signal->n_nexus >= NEXUS_INDEX_MIN)
      build_index(signal);
   else if (signal->index != NULL)
      update_index(signal, new);

   return new;
}

static rt_nexus_t *split_nexus_slow(rt_model_t *m, rt_signal_t *s,
                                    int offset, int count)
{
   assert(offset + count <= s->shared.size / s->nexus.size || count == 0);

   rt_nexus_t *result = NULL;
   for (rt_nexus_t *it = lookup_index(s, &offset); count > 0; it = it->chain) {
      if (offset >= it->width) {
         offset -= it->width;
         continue;
      }
      else if (offset > 0) {
         clone_nexus(m, it, offset);
         offset = 0;
         continue;
      }
      else {
         if (it->width > count)
            clone_nexus(m, it, count);

         count -= it->width;

         if (result == NULL)
            result = it;
      }
   }

   return result;
}

static inline rt_nexus_t *split_nexus(rt_model_t *m, rt_signal_t *s,
                                      int offset, int count)
{
   MULTITHREADED_ONLY(assert_lock_held(&s->lock));

   rt_nexus_t *n0 = &(s->nexus);
   if (likely(offset == 0 && n0->width == count))
      return n0;
   else if (offset == 0 && count == s->shared.size / n0->size)
      return n0;

   return split_nexus_slow(m, s, offset, count);
}

static void setup_signal(rt_model_t *m, rt_signal_t *s, tree_t where,
                         unsigned count, unsigned size, sig_flags_t flags,
                         unsigned offset)
{
   rt_scope_t *parent = model_thread(m)->active_scope;

   s->where   = where;
   s->n_nexus = 1;
   s->offset  = offset;
   s->parent  = parent;

   s->shared.flags = flags;
   assert(size <= sizeof(uint64_t));
   s->shared.size  = count * size;

   if (size > 1)
      s->shared.flags |= SIG_F_SLOW_DEPOSIT;

   APUSH(parent->signals, s);

   s->nexus.width        = count;
   s->nexus.size         = size;
   s->nexus.n_sources    = 0;
   s->nexus.offset       = 0;
   s->nexus.flags        = (flags & NET_F_SHARED) | NET_F_FAST_DRIVER
      | NET_F_HAS_INITIAL;
   s->nexus.signal       = s;
   s->nexus.pending      = NULL;
   s->nexus.active_delta = DELTA_CYCLE_MAX;
   s->nexus.event_delta  = DELTA_CYCLE_MAX;
   s->nexus.last_event   = TIME_HIGH;

   *m->nexus_tail = &(s->nexus);
   m->nexus_tail = &(s->nexus.chain);

   m->n_signals++;
}

static rt_scope_t *program_scope(rt_scope_t *s)
{
   // Find the instance of the program outside of any generate block

   for (rt_scope_t *it = s; it != NULL && it->kind == SCOPE_INSTANCE;
        it = it->parent) {
      vlog_node_t body = vlog_block_body(it->where);
      if (body != NULL && vlog_flags(body) & VLOG_F_PROGRAM)
         return it;
   }

   return s;
}

static void setup_program(rt_model_t *m, rt_proc_t *p)
{
   // The procedures of a program run after those of the design and the
   // simulation ends with the last of them, see 1800-2023 section 24.3

   p->wakeable.reactive = true;
   (void)get_fork(p);   // Used to terminate the process

   rt_scope_t *s = program_scope(p->scope);
   if (s->n_initial++ == 0)
      m->n_programs++;
}

static void setup_process(rt_model_t *m, rt_proc_t *p, const char *path)
{
   switch (tree_kind(p->where)) {
   case T_VERILOG:
      {
         vlog_node_t v = tree_vlog(p->where);
         switch (vlog_kind(v)) {
         case V_ASSIGN:
         case V_PORT_MAP:
         case V_GATE_INST:
         case V_NET_DECL:
            p->wakeable.reschedule = true;
            p->name = ident_sprintf("%s:%s", path, istr(tree_ident(p->where)));
            break;
         case V_UDP_TABLE:
            // TODO: reschedule = (vlog_subkind(v) == V_UDP_COMB);
            p->wakeable.reschedule = true;
            p->name = ident_sprintf("%s:_udp", path);
            break;
         case V_INITIAL:
            if (vlog_flags(v) & VLOG_F_PROGRAM)
               setup_program(m, p);
            // Fall-through
         case V_ALWAYS:
         case V_FINAL:
            p->name = ident_sprintf("%s:%s", path, istr(tree_ident(p->where)));
            break;
         case V_TCHECK:
            // TODO: Should names here be unique ?
            p->name = ident_sprintf("%s", path);
            if (vlog_params(v) > 3 && vlog_kind(vlog_param(v, 3)) != V_EMPTY)
               p->wakeable.reactive = true;   // Changes the notifier
            else
               p->wakeable.postponed = true;
            break;
         default:
            should_not_reach_here();
         }
      }
      break;
   case T_IMPLICIT_SIGNAL:
      p->wakeable.reschedule = (tree_subkind(p->where) != IMPLICIT_DELAYED);
      // Fall-through
   case T_INERTIAL:
      {
         const char *suffix = istr(ident_downcase(tree_ident(p->where)));
         p->name = ident_sprintf("%s:%s", path, suffix);
      }
      break;
   case T_PARAM:  // Conversion function
      p->name = jit_get_name(get_model()->jit, p->closure.handle);
      p->wakeable.reschedule = true;
      break;
   default:
      should_not_reach_here();
   }
}

static void copy_sub_signal_sources(rt_scope_t *scope, void *buf,
                                    uint32_t base, uint32_t stride,
                                    unsigned max)
{
   // Copy the part of each source between BASE and BASE + STRIDE

   assert(is_signal_scope(scope));

   for (int i = 0; i < scope->signals.count; i++) {
      rt_signal_t *s = scope->signals.items[i];
      rt_nexus_t *n = &(s->nexus);
      for (unsigned i = 0; i < s->n_nexus; i++, n = n->chain) {
         const uint32_t start = s->offset + n->offset;
         const uint32_t end = start + n->size * n->width;
         const uint32_t from = MAX(start, base);
         const uint32_t to = MIN(end, base + stride);

         if (from >= to || n->n_sources == 0)
            continue;

         unsigned o = 0;
         for (rt_source_t *src = &(n->sources); src && o < max;
              src = src->chain_input) {
            const void *data = source_value(n, src);
            if (data == NULL)
               continue;

            memcpy(buf + from - base + (o++ * stride), data + from - start,
                   to - from);
         }
      }
   }

   for (int i = 0; i < scope->children.count; i++)
      copy_sub_signal_sources(scope->children.items[i], buf, base,
                              stride, max);
}

static void *source_value(rt_nexus_t *nexus, rt_source_t *src)
{
   switch (src->tag) {
   case SOURCE_DRIVER:
      if (unlikely(src->disconnected))
         return NULL;
      else
         return value_ptr(nexus, &(src->u.driver.waveforms.value));

   case SOURCE_PORT:
      if (src->u.port.input->flags & NET_F_EFFECTIVE)
         return nexus_driving(src->u.port.input);
      else
         return nexus_effective(src->u.port.input);

   case SOURCE_FORCING:
   case SOURCE_ASSIGN:
   case SOURCE_DEPOSIT:
      assert(src->disconnected);
      return NULL;

   case SOURCE_ACTIVE:
      should_not_reach_here();
   }

   return NULL;
}

static void call_resolution(rt_model_t *m, rt_nexus_t *n, res_memo_t *r,
                            int nonnull, rt_source_t *s0)
{
   if ((n->flags & NET_F_R_IDENT) && nonnull == 1) {
      // Resolution function behaves like identity for a single driver
      put_driving(m, n, source_value(n, s0));
   }
   else if ((r->flags & R_MEMO) && nonnull == 1) {
      // Resolution function has been memoised so do a table lookup

      model_thread_t *thread = model_thread(m);
      assert(thread->tlab != NULL);

      const uint32_t mark = tlab_mark(thread->tlab);

      void *resolved = tlab_alloc(thread->tlab, n->width * n->size);
      char *p0 = source_value(n, s0);

      for (int j = 0; j < n->width; j++) {
         const int index = ((uint8_t *)p0)[j];
         ((int8_t *)resolved)[j] = r->tab1[index];
      }

      put_driving(m, n, resolved);
      tlab_trim(thread->tlab, mark);
   }
   else if ((r->flags & R_MEMO) && nonnull == 2) {
      // Resolution function has been memoised so do a table lookup

      model_thread_t *thread = model_thread(m);
      assert(thread->tlab != NULL);

      const uint32_t mark = tlab_mark(thread->tlab);

      void *resolved = tlab_alloc(thread->tlab, n->width * n->size);

      char *p0 = source_value(n, s0), *p1 = NULL;
      for (rt_source_t *s1 = s0->chain_input;
           s1 && (p1 = source_value(n, s1)) == NULL;
           s1 = s1->chain_input)
         ;

      for (int j = 0; j < n->width; j++)
         ((int8_t *)resolved)[j] = r->tab2[(int)p0[j]][(int)p1[j]];

      put_driving(m, n, resolved);
      tlab_trim(thread->tlab, mark);
   }
   else if (r->flags & R_COMPOSITE) {
      // Call resolution function of composite type

      rt_scope_t *scope = n->signal->parent;
      for (rt_scope_t *p = scope->parent; is_signal_scope(p); p = p->parent) {
         if (p->flags & SCOPE_F_RESOLVED)
            scope = p;
      }

      uint32_t size = scope->size;
      if (scope->kind == SCOPE_ARRAY && scope->children.count == 0
          && (scope->flags & SCOPE_F_RESOLVED))
         size = n->signal->shared.size;   // Bounds may not be constant

      TRACE("resolved composite signal needs %d bytes", size);

      model_thread_t *thread = model_thread(m);
      assert(thread->tlab != NULL);

      const uint32_t mark = tlab_mark(thread->tlab);

      const uint32_t start = n->signal->offset + n->offset;
      const uint32_t end = start + n->width * n->size;

      uint8_t *resolved = tlab_alloc(thread->tlab, end - start);
      uint8_t *inputs = tlab_alloc(thread->tlab, nonnull * size);

      // A signal with resolved array elements calls the function for each
      uint32_t base = start - (start - scope->offset) % size;
      for (; base < end; base += size) {
         memset(inputs, '\0', nonnull * size);
         copy_sub_signal_sources(scope, inputs, base, size, nonnull);

         const uint32_t from = MAX(start, base);
         const uint32_t to = MIN(end, base + size);

         const uint32_t call_mark = tlab_mark(thread->tlab);

         jit_scalar_t result;
         if (!jit_try_call(m->jit, r->closure.handle, &result,
                           r->closure.args[0], inputs, nonnull)) {
            m->force_stop = true;
            break;
         }

         memcpy(resolved + from - start, result.pointer + from - base,
                to - from);
         tlab_trim(thread->tlab, call_mark);
      }

      if (base >= end)
         put_driving(m, n, resolved);

      tlab_trim(thread->tlab, mark);
   }
   else {
      model_thread_t *thread = model_thread(m);
      assert(thread->tlab != NULL);

      const uint32_t mark = tlab_mark(thread->tlab);

      void *resolved = tlab_alloc(thread->tlab, n->width * n->size);

      for (int j = 0; j < n->width; j++) {
#define CALL_RESOLUTION_FN(type) do {                                   \
            type vals[nonnull];                                         \
            unsigned o = 0;                                             \
            for (rt_source_t *s = s0; s; s = s->chain_input) {          \
               const void *data = source_value(n, s);                   \
               if (data != NULL)                                        \
                  vals[o++] = ((const type *)data)[j];                  \
            }                                                           \
            assert(o == nonnull);                                       \
            type *p = (type *)resolved;                                 \
            jit_scalar_t result;                                        \
            if (!jit_try_call(m->jit, r->closure.handle, &result,       \
                              r->closure.args[0], vals, nonnull))       \
               m->force_stop = true;                                    \
            p[j] = result.integer;                                      \
         } while (0)

         FOR_ALL_SIZES(n->size, CALL_RESOLUTION_FN);
      }

      put_driving(m, n, resolved);
      tlab_trim(thread->tlab, mark);
   }
}

static rt_source_t *get_pseudo_source(rt_model_t *m, rt_nexus_t *n,
                                      source_kind_t kind)
{
   assert(is_pseudo_source(kind));

   if (n->n_sources > 0) {
      for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
         if (s->tag == kind)
            return s;
      }
   }

   if (n->n_sources == 0 && (n->flags & NET_F_EFFECTIVE)
       && tree_kind(n->signal->where) != T_VERILOG) {
      // The memory for the default value is shared with the driving value
      // so save it in a driver without a process
      rt_source_t *d = add_source(m, n, SOURCE_DRIVER);
      d->u.driver.waveforms.value = alloc_value(m, n);
      copy_value_ptr(n, &(d->u.driver.waveforms.value), nexus_driving(n));
   }

   return add_source(m, n, kind);
}

static void update_forced_flag(rt_nexus_t *n)
{
   // The signal may still be controlled by a procedural assign after the
   // release of a force and the other way round

   n->flags &= ~NET_F_FORCED;

   if (n->n_sources > 0) {
      for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
         if (!s->disconnected
             && (s->tag == SOURCE_FORCING || s->tag == SOURCE_ASSIGN))
            set_slow_flag(n, NET_F_FORCED);
      }
   }
}

static inline bool is_default_value(rt_source_t *s)
{
   return s->tag == SOURCE_DRIVER && s->u.driver.proc == NULL;
}

static rt_switch_t *next_switch(const rt_switch_t *s, const rt_nexus_t *n)
{
   return s->ends[0] == n ? s->chain[0] : s->chain[1];
}

static uint8_t pass_switch(const rt_switch_t *s, uint8_t value)
{
   // Reduction of the strength in 1800-2023 sections 28.13 and 28.14
   static const uint8_t reduce[2][8] = {
      { 0, 1, 2, 3, 4, 5, 6, 6 },
      { 0, 1, 1, 2, 2, 3, 5, 5 },
   };

   const uint8_t *map = reduce[s->resistive];
   return (value & 3) | map[(value >> 2) & 7] << 2 | map[value >> 5] << 5;
}

static uint8_t resolve_switch_net(rt_model_t *m, rt_nexus_t *n,
                                  uint8_t *values, int count)
{
   res_memo_t *r = n->signal->resolution;

   if (count == 0)
      return 2;    // High impedance
   else if (r == NULL)
      return values[0];

   jit_scalar_t result;
   if (!jit_try_call(m->jit, r->closure.handle, &result,
                     r->closure.args[0], values, count)) {
      m->force_stop = true;
      return values[0];
   }

   return result.integer;
}

static void put_switch_value(rt_model_t *m, rt_nexus_t *n, uint8_t value)
{
   if (n->flags & NET_F_EFFECTIVE) {
      *(uint8_t *)nexus_driving(n) = value;
      n->flags &= ~NET_F_HAS_INITIAL;

      if (!(n->flags & NET_F_PENDING)) {
         set_slow_flag(n, NET_F_PENDING);
         heap_insert(m->effective_heap, MAX_RANK - n->rank, n);
         m->next_is_delta = true;
      }
   }
   else
      put_effective(m, n, &value);
}

static uint8_t switch_range(uint8_t value)
{
   // Keep only the strengths of the values that the net can have

   switch (value & 3) {
   case 0:  return value & 0x1c;
   case 1:  return value & 0xe0;
   case 2:  return 0;
   default: return value & 0xfc;
   }
}

static void calculate_switch_value(rt_model_t *m, rt_nexus_t *first)
{
   // The nets connected by bidirectional switches which are closed are
   // resolved together.  The values start from the drivers of each net
   // and pass through the switches until nothing changes, so a value
   // cannot hold itself in a loop of switches.

   typedef struct {
      rt_nexus_t *nexus;
      unsigned    first;      // Values of the sources of this net
      unsigned    count;
      unsigned    degree;
      bool        fixed;
      uint8_t     value[2];   // With unknown switches open and closed
   } group_net_t;

   SCOPED_A(group_net_t) nets = AINIT;
   SCOPED_A(uint8_t) sources = AINIT;
   ihash_t *index = ihash_new(16);
   bool unknown = false;
   unsigned max_values = 0;

   APUSH(nets, ((group_net_t){ .nexus = first }));
   ihash_put(index, (uintptr_t)first, (void *)(uintptr_t)1);

   for (unsigned i = 0; i < nets.count; i++) {
      rt_nexus_t *n = nets.items[i].nexus;
      assert(n->width == 1 && n->size == 1);

      group_net_t g = { .nexus = n, .first = sources.count };

      if (n->n_sources > 0) {
         for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
            if (s->disconnected)
               continue;
            else if (is_pseudo_source(s->tag)) {
               // Forced or deposited value
               if (s->tag == SOURCE_DEPOSIT)
                  s->disconnected = 1;

               const uint8_t *p =
                  value_ptr(n, &(s->u.pseudo.waveforms.value));
               g.fixed = true;
               g.value[0] = g.value[1] = *p;
               break;
            }

            const uint8_t *p = source_value(n, s);
            if (p != NULL)
               APUSH(sources, *p);
         }
      }

      g.count = sources.count - g.first;

      for (rt_switch_t *s = hash_get(m->switches, n); s != NULL;
           s = next_switch(s, n)) {
         if (s->state == SWITCH_OPEN)
            continue;

         unknown |= s->state == SWITCH_UNKNOWN;
         g.degree++;

         rt_nexus_t *other = s->ends[s->ends[0] == n];
         if (ihash_get(index, (uintptr_t)other) == NULL) {
            APUSH(nets, ((group_net_t){ .nexus = other }));
            ihash_put(index, (uintptr_t)other,
                      (void *)(uintptr_t)nets.count);
         }
      }

      max_values = MAX(max_values, g.count + g.degree);
      nets.items[i] = g;
   }

   uint8_t *values LOCAL = xmalloc(max_values + 1);

   for (int pass = 0; pass < (unknown ? 2 : 1); pass++) {
      for (unsigned i = 0; i < nets.count; i++) {
         group_net_t *g = &(nets.items[i]);
         if (!g->fixed) {
            memcpy(values, sources.items + g->first, g->count);
            g->value[pass] =
               resolve_switch_net(m, g->nexus, values, g->count);
         }
      }

      bool changed = true;
      for (unsigned limit = 0; changed && limit < nets.count * 8 + 8;
           limit++) {
         changed = false;

         for (unsigned i = 0; i < nets.count; i++) {
            group_net_t *g = &(nets.items[i]);
            if (g->fixed)
               continue;

            unsigned count = g->count;
            memcpy(values, sources.items + g->first, count);

            for (rt_switch_t *s = hash_get(m->switches, g->nexus); s != NULL;
                 s = next_switch(s, g->nexus)) {
               if (s->state == SWITCH_OPEN
                   || (s->state == SWITCH_UNKNOWN && pass == 0))
                  continue;

               rt_nexus_t *other = s->ends[s->ends[0] == g->nexus];
               const uintptr_t pos =
                  (uintptr_t)ihash_get(index, (uintptr_t)other);
               assert(pos > 0);

               const uint8_t in = nets.items[pos - 1].value[pass];
               if ((in & 3) != 2)
                  values[count++] = pass_switch(s, in);
            }

            const uint8_t next =
               resolve_switch_net(m, g->nexus, values, count);
            if (next != g->value[pass]) {
               g->value[pass] = next;
               changed = true;
            }
         }
      }
   }

   for (unsigned i = 0; i < nets.count; i++) {
      group_net_t *g = &(nets.items[i]);
      rt_nexus_t *n = g->nexus;

      uint8_t value = g->value[0];
      if (unknown && g->value[1] != value) {
         // The value depends on the unknown state of a switch
         const uint8_t a = switch_range(value);
         const uint8_t b = switch_range(g->value[1]);
         if ((value & 3) != (g->value[1] & 3))
            value = MAX(a & 0x1c, b & 0x1c) | MAX(a & 0xe0, b & 0xe0) | 3;
         else if ((a >> 2) < (b >> 2))
            value = g->value[1];
      }

      n->active_delta = m->iteration;
      put_switch_value(m, n, value);

      if (i == 0)
         continue;   // The caller updates the outputs

      for (rt_source_t *o = n->outputs; o; o = o->chain_output) {
         switch (o->tag) {
         case SOURCE_PORT:
            defer_driving_update(m, o->u.port.output);
            m->next_is_delta = true;
            break;
         case SOURCE_ACTIVE:
            wakeup_one(m, o->u.wakeable);
            break;
         default:
            should_not_reach_here();
         }
      }
   }

   ihash_free(index);
}

static void calculate_driving_value(rt_model_t *m, rt_nexus_t *n)
{
   if (unlikely(n->flags & NET_F_SWITCH)) {
      calculate_switch_value(m, n);
      return;
   }

   // Algorithm for driving values is in LRM 08 section 14.7.3.2

   // If S has no source, then the driving value of S is given by the
   // default value associated with S
   if (n->n_sources == 0) {
      put_driving(m, n, nexus_initial(n));
      return;
   }

   res_memo_t *r = n->signal->resolution;

   int nonnull = 0;
   rt_source_t *s0 = NULL, *assign = NULL;
   for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
      if (s->disconnected)
         continue;
      else if (s->tag == SOURCE_ASSIGN) {
         assign = s;   // There may also be a force
         continue;
      }
      else if (s->tag == SOURCE_FORCING) {
         // If S is driving-value forced, the driving value of S is
         // unchanged from its previous value; no further steps are
         // required.
         put_driving(m, n, value_ptr(n, &(s->u.pseudo.waveforms.value)));
         return;
      }
      else if (s->tag == SOURCE_DEPOSIT) {
         // If a driving-value deposit is scheduled for S or for a
         // signal of which S is a subelement, the driving value of S is
         // the driving deposit value for S or the element of the
         // driving deposit value for the signal of which S is a
         // subelement, as appropriate.
         s->disconnected = 1;
         put_driving(m, n, value_ptr(n, &(s->u.pseudo.waveforms.value)));
         return;
      }
      else if (s0 == NULL)
         s0 = s;
      nonnull++;
   }

   if (unlikely(assign != NULL))
      put_driving(m, n, value_ptr(n, &(assign->u.pseudo.waveforms.value)));
   else if (unlikely(s0 == NULL)) {
      // If S is of signal kind register and all the sources of S have
      // values determined by the null transaction, then the driving
      // value of S is unchanged from its previous value.
      if (n->signal->shared.flags & SIG_F_REGISTER)
         put_driving(m, n, nexus_effective(n));
      else if (r == NULL || is_pseudo_source(n->sources.tag))
         put_driving(m, n, nexus_initial(n));
      else
         call_resolution(m, n, r, nonnull, s0);
   }
   else if (r == NULL || is_default_value(s0)) {
      switch (s0->tag) {
      case SOURCE_DRIVER:
         // If S has one source that is a driver and S is not a resolved
         // signal, then the driving value of S is the current value of
         // that driver.
         assert(!s0->disconnected);
         put_driving(m, n, value_ptr(n, &(s0->u.driver.waveforms.value)));
         break;

      case SOURCE_PORT:
         // If S has one source that is a port and S is not a resolved
         // signal, then the driving value of S is the driving value of
         // the formal part of the association element that associates S
         // with that port
         if (s0->u.port.input->flags & NET_F_EFFECTIVE)
            put_driving(m, n, nexus_driving(s0->u.port.input));
         else
            put_driving(m, n, nexus_effective(s0->u.port.input));
         break;

      default:
         break;
      }
   }
   else {
      // Otherwise, the driving value of S is obtained by executing the
      // resolution function associated with S
      call_resolution(m, n, r, nonnull, s0);
   }
}

static void calculate_effective_value(rt_model_t *m, rt_nexus_t *n)
{
   // Algorithm for effective values is in LRM 08 section 14.7.7.3

   // If S is a connected port of mode in or inout, then the effective
   // value of S is the same as the effective value of the actual part
   // of the association element that associates an actual with S
   if (n->flags & NET_F_INOUT) {
      for (rt_source_t *s = n->outputs; s; s = s->chain_output) {
         if (s->tag == SOURCE_PORT) {
            put_effective(m, n, nexus_effective(s->u.port.output));
            return;
         }
      }
   }

   // If S is a signal declared by a signal declaration, a port of mode
   // out or buffer, or an unconnected port of mode inout, then the
   // effective value of S is the same as the driving value of S.
   if (n->flags & NET_F_EFFECTIVE)
      put_effective(m, n, nexus_driving(n));

   // If S is an unconnected port of mode in, the effective value of S
   // is given by the default value associated with S.
}

static void calculate_initial_value(rt_model_t *m, rt_nexus_t *n)
{
   calculate_driving_value(m, n);

   if (n->flags & NET_F_EFFECTIVE) {
      // Driving and effective values must be calculated separately
      assert(n->flags & NET_F_PENDING);
   }
   else {
      // Effective value is always the same as the driving value
      memcpy(nexus_last_value(n), nexus_effective(n), n->size * n->width);
   }
}

static void update_rank(rt_nexus_t *n, int min)
{
   if (n->rank >= min)
      return;
   else if (min > MAX_RANK)
      fatal_at(tree_loc(n->signal->where), "signal rank is greater "
               "than the maximum supported %d", MAX_RANK);

   // Avoid infinite recursion if the net contains cycles
   n->rank = MAX_RANK;

   for (rt_source_t *o = n->outputs; o; o = o->chain_output) {
      switch (o->tag) {
      case SOURCE_PORT:
         update_rank(o->u.port.output, min + 1);
         break;
      default:
         should_not_reach_here();
      }
   }

   n->rank = min;
}

cover_data_t *get_coverage(rt_model_t *m)
{
   return m->cover;
}

#if TRACE_SIGNALS
static void dump_one_signal(rt_model_t *m, rt_scope_t *scope, rt_signal_t *s,
                            tree_t alias)
{
   rt_nexus_t *n = &(s->nexus);

   LOCAL_TEXT_BUF tb = tb_new();
   if (is_signal_scope(scope))
      tb_printf(tb, "%s.", istr(scope->name));
   tb_cat(tb, istr(tree_ident(alias ?: s->where)));
   if (alias != NULL)
      tb_append(tb, '*');

   for (int nth = 0; nth < s->n_nexus; nth++, n = n->chain) {
      int n_outputs = 0;
      for (rt_source_t *s = n->outputs; s != NULL; s = s->chain_output)
         n_outputs++;

      const void *driving = NULL;
      if (n->flags & NET_F_EFFECTIVE)
         driving = nexus_driving(n);

      fprintf(stderr, "%-20s %-5d %-4d %-7d %-7d %-4d ",
              nth == 0 ? tb_get(tb) : "+",
              n->width, n->size, n->n_sources, n_outputs, n->rank);

      if (n->event_delta == m->iteration && n->last_event == m->now)
         fprintf(stderr, "%s -> ", fmt_nexus(n, nexus_last_value(n)));

      fputs(fmt_nexus(n, nexus_effective(n)), stderr);

      if (driving != NULL)
         fprintf(stderr, " (%s)", fmt_nexus(n, driving));

      fputs("\n", stderr);
   }
}

static void dump_signals(rt_model_t *m, rt_scope_t *scope)
{
   if (scope->signals.count == 0 && scope->children.count == 0)
      return;

   if (!is_signal_scope(scope)) {
      const char *sname = istr(scope->name);
      fprintf(stderr, "== %s ", sname);
      for (int pad = 74 - strlen(sname); pad > 0; pad--)
         fputc('=', stderr);
      fputc('\n', stderr);

      fprintf(stderr, "%-20s %5s %4s %7s %7s %4s %s\n",
              "Signal", "Width", "Size", "Sources", "Outputs", "Rank", "Value");
   }

   for (int i = 0; i < scope->signals.count; i++)
      dump_one_signal(m, scope, scope->signals.items[i], NULL);

   for (int i = 0; i < scope->aliases.count; i++) {
      rt_alias_t *a = scope->aliases.items[i];
      dump_one_signal(m, scope, a->signal, a->where);
   }

   for (int i = 0; i < scope->children.count; i++) {
      rt_scope_t *c = scope->children.items[i];
      if (is_signal_scope(c))
         dump_signals(m, c);
   }

   for (int i = 0; i < scope->children.count; i++) {
      rt_scope_t *c = scope->children.items[i];
      if (!is_signal_scope(c))
         dump_signals(m, c);
   }
}
#endif   // TRACE_SIGNALS

static text_buf_t *signal_full_name(rt_signal_t *s)
{
   text_buf_t *tb = tb_new();
   if (is_signal_scope(s->parent))
      tb_printf(tb, "%s.", istr(s->parent->name));
   tb_cat(tb, istr(tree_ident(s->where)));
   return tb;
}

static void check_undriven_std_logic(rt_nexus_t *n)
{
   // Print a warning if any STD_LOGIC signal has multiple sources one
   // of which is an undriven port with initial value 'U'. The resolved
   // value will then always be 'U' which often confuses users.

   if (n->n_sources < 2 || !(n->signal->shared.flags & SIG_F_STD_LOGIC))
      return;

   rt_signal_t *undriven = NULL;
   for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
      if (s->tag == SOURCE_PORT) {
         rt_nexus_t *input = s->u.port.input;
         if (input->n_sources == 0) {
            const unsigned char *init = nexus_effective(input), *p = init;
            for (; *p == 0 && p < init + input->width; p++);

            if (p == init + input->width)
               undriven = s->u.port.input->signal;
         }
      }
   }

   if (undriven == NULL)
      return;

   LOCAL_TEXT_BUF sig_name = signal_full_name(n->signal);
   LOCAL_TEXT_BUF port_name = signal_full_name(undriven);

   const loc_t *sig_loc = tree_loc(n->signal->where);
   rt_scope_t *sig_scope = n->signal->parent;
   for (; is_signal_scope(sig_scope); sig_scope = sig_scope->parent)
      sig_loc = tree_loc(sig_scope->where);

   const loc_t *port_loc = tree_loc(undriven->where);
   rt_scope_t *port_scope = undriven->parent;
   for (; is_signal_scope(port_scope); port_scope = port_scope->parent)
      port_loc = tree_loc(port_scope->where);

   diag_t *d = diag_new(DIAG_WARN, sig_loc);
   diag_printf(d, "%ssignal %s has %d sources including port %s which has "
               "initial value 'U' and no driver in instance %s",
               n->signal->n_nexus > 1 ? "sub-element of " : "",
               tb_get(sig_name), n->n_sources,
               tb_get(port_name), istr(tree_ident(port_scope->where)));
   diag_hint(d, sig_loc, "signal %s declared here", tb_get(sig_name));
   diag_hint(d, port_loc, "sourced by port %s which always contributes 'U'",
             tb_get(port_name));
   diag_hint(d, NULL, "the resolved value will always be 'U' which was almost "
             "certainly not intended");
   diag_emit(d);

   // Prevent multiple warnings for the same signal
   n->signal->shared.flags &= ~SIG_F_STD_LOGIC;
}

static void create_processes(rt_model_t *m, rt_scope_t *s)
{
   for (int i = 0; i < s->children.count; i++) {
      if (s->children.items[i]->kind == SCOPE_INSTANCE)
         create_processes(m, s->children.items[i]);
   }

   if (s->kind != SCOPE_INSTANCE)
      return;

   tree_t hier = tree_decl(s->where, 0);
   assert(tree_kind(hier) == T_HIER);

   LOCAL_TEXT_BUF tb = tb_new();
   get_path_name(s, tb);

   ident_t path = ident_new(tb_get(tb));
   ident_t sym_prefix = tree_ident2(hier);

   const int nstmts = tree_stmts(s->where);
   for (int i = 0; i < nstmts; i++) {
      tree_t t = tree_stmt(s->where, i);
      switch (tree_kind(t)) {
      case T_PROCESS:
         {
            ident_t name = tree_ident(t);
            ident_t sym = ident_prefix(sym_prefix, name, '.');

            rt_proc_t *p = xcalloc(sizeof(rt_proc_t));
            p->where     = t;
            p->name      = ident_prefix(path, ident_downcase(name), ':');
            p->scope     = s;
            p->privdata  = mptr_new(m->mspace, "process privdata");

            p->closure.handle = jit_lazy_compile(m->jit, sym);
            p->closure.nargs = 1;
            p->closure.args[0].pointer = NULL;

            p->wakeable.kind      = W_PROC;
            p->wakeable.pending   = false;
            p->wakeable.delayed   = false;
            p->wakeable.postponed = !!(tree_flags(t) & TREE_F_POSTPONED);
            p->wakeable.comb      = is_comb_proc(p);

            APUSH(s->procs, p);
         }
         break;

      case T_PSL_DIRECT:
         {
            psl_node_t psl = tree_psl(t);

            const psl_kind_t kind = psl_kind(psl);
            if (kind != P_ASSERT && kind != P_COVER)
               continue;

            ident_t name = tree_ident(t);
            ident_t sym = ident_prefix(sym_prefix, name, '.');

            rt_prop_t *p = xcalloc(sizeof(rt_prop_t));
            p->where    = tree_psl(t);
            p->handle   = jit_lazy_compile(m->jit, sym);
            p->scope    = s;
            p->name     = sym;
            p->privdata = mptr_new(m->mspace, "property privdata");

            p->wakeable.kind    = W_PROPERTY;
            p->wakeable.pending = false;
            p->wakeable.delayed = false;

            APUSH(s->properties, p);
         }
         break;

      default:
         break;
      }
   }
}

static bool is_vlog_signal(rt_signal_t *s)
{
   // True for a signal declared in a Verilog module including its ports
   switch (tree_kind(s->where)) {
   case T_VERILOG:
      return true;
   case T_PORT_DECL:
      {
         if (s->parent->kind != SCOPE_INSTANCE
             || tree_kind(s->parent->where) != T_BLOCK)
            return false;

         tree_t hier = tree_decl(s->parent->where, 0);
         return tree_kind(hier) == T_HIER && tree_subkind(hier) == T_VERILOG;
      }
   default:
      return false;
   }
}

static bool is_driven_vlog_net(rt_nexus_t *n)
{
   // True for a Verilog net that has a known bit or is driven to Z after
   // initialisation: a net is X before its drivers are evaluated
   if (n->size != 1 || n->signal->resolution == NULL)
      return false;
   else if (!is_vlog_signal(n->signal))
      return false;

   const uint8_t *value = nexus_effective(n);
   for (int i = 0; i < n->width; i++) {
      if (value[i] != LOGIC_Z && (value[i] & LOGIC_X) != LOGIC_X)
         return true;
   }

   return false;
}

static bool is_driven_vlog_var(rt_nexus_t *n)
{
   // True for a variable with a continuous assignment which gives it a
   // value other than its default
   if (n->n_sources == 0 || n->signal->resolution != NULL)
      return false;
   else if (!(n->flags & NET_F_HAS_INITIAL))
      return false;   // Default value is not preserved
   else if (!is_vlog_signal(n->signal))
      return false;

   return memcmp(nexus_initial(n), nexus_effective(n),
                 n->width * n->size) != 0;
}

static void async_zero_event(rt_model_t *m, void *arg)
{
   rt_nexus_t *n = arg;

   // The continuous assignments that drive the net ran before the
   // procedures waiting for a change of the net: a net was Z before
   // them and a variable had its default value
   if (n->signal->resolution != NULL)
      memset(nexus_last_value(n), LOGIC_Z, n->width);
   else if (n->flags & NET_F_HAS_INITIAL)
      memcpy(nexus_last_value(n), nexus_initial(n), n->width * n->size);

   notify_event(m, n);
}

static void settle_initial_values(rt_model_t *m)
{
   // Run the conversions, guard expressions and so on which depend on the
   // initial values and then propagate the results.  The changes made by
   // a Verilog continuous assignment are events in the first cycle.

   do {
      bool verilog = false;
      for (int i = 0; i < m->reschedq.count; i++) {
         const defer_task_t *task = &(m->reschedq.tasks[i]);
         if (task->fn != async_run_process)
            verilog = true;
         else {
            rt_proc_t *proc = task->arg;
            verilog |= tree_kind(proc->where) == T_VERILOG;
         }

         (*task->fn)(m, task->arg);
      }
      m->reschedq.count = 0;

      if (verilog)
         break;

      while (heap_size(m->driving_heap) > 0) {
         rt_nexus_t *n = heap_extract_min(m->driving_heap);
         update_driving(m, n, true);
      }

      while (heap_size(m->effective_heap) > 0) {
         rt_nexus_t *n = heap_extract_min(m->effective_heap);
         update_effective(m, n);
      }
   } while (m->reschedq.count > 0);

   // LRM 93 section 12.6.4: the value of S'DELAYED is set to the initial
   // value of the prefix.  The first run of the process does this and the
   // second in the first simulation cycle schedules the transaction.
   for (int i = 0; i < m->procq.count; i++) {
      if (m->procq.tasks[i].fn != async_run_process)
         continue;

      rt_proc_t *proc = m->procq.tasks[i].arg;
      if (tree_kind(proc->where) != T_IMPLICIT_SIGNAL
          || tree_subkind(proc->where) != IMPLICIT_DELAYED)
         continue;

      async_run_process(m, proc);
      set_pending(&proc->wakeable);
   }

   // The initial value is assumed to have been the value of the signal
   // for an infinite length of time prior to the start of simulation
   for (rt_nexus_t *n = m->nexuses; n != NULL; n = n->chain) {
      if (n->last_event == TIME_HIGH
          || tree_kind(n->signal->where) == T_VERILOG)
         continue;

      memcpy(nexus_last_value(n), nexus_effective(n), n->size * n->width);
      n->active_delta = DELTA_CYCLE_MAX;
      n->event_delta  = DELTA_CYCLE_MAX;
      n->last_event   = TIME_HIGH;
   }
}

void model_reset(rt_model_t *m)
{
   MODEL_ENTRY(m);

   // Re-read options as these may have changed
   m->stop_delta = opt_get_int(OPT_STOP_DELTA);
   m->shuffle    = opt_get_int(OPT_SHUFFLE_PROCS);
   m->idle_skip  = m->cover == NULL ? opt_get_int(OPT_IDLE_SKIP) : IDLE_RUN;

   __trace_on = opt_get_int(OPT_RT_TRACE);

   create_processes(m, m->root);

   nvc_rusage(&m->ready_rusage);

   // Initialisation is described in LRM 93 section 12.6.4

   reset_scope(m, m->root);

   if (m->force_stop)
      return;   // Error in intialisation

#if TRACE_SIGNALS > 0
   if (__trace_on)
      dump_signals(m, m->root);
#endif

   TRACE("calculate initial signal values");

   model_thread_t *thread = model_thread(m);
   thread->tlab = tlab_acquire(m->jit);

   // The signals in the model are updated as follows in an order such
   // that if a given signal R depends upon the current value of another
   // signal S, then the current value of S is updated prior to the
   // updating of the current value of R.

   for (rt_nexus_t *n = m->nexuses; n != NULL; n = n->chain) {
      // The initial value of each driver is the default value of the signal
      if (n->n_sources > 0) {
         for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
            if (s->tag == SOURCE_DRIVER)
               copy_value_ptr(n, &(s->u.driver.waveforms.value),
                              nexus_effective(n));
         }
      }

      if (n->rank > 0 || n->n_sources > 1)
         heap_insert(m->driving_heap, n->rank, n);
      else {
         calculate_initial_value(m, n);
         check_undriven_std_logic(n);
      }
   }

   while (heap_size(m->driving_heap) > 0) {
      rt_nexus_t *n = heap_extract_min(m->driving_heap);
      calculate_initial_value(m, n);
      check_undriven_std_logic(n);
   }

   // Update effective values after all initial driving values calculated
   while (heap_size(m->effective_heap) > 0) {
      rt_nexus_t *n = heap_extract_min(m->effective_heap);
      n->flags &= ~NET_F_PENDING;

      calculate_effective_value(m, n);
   }

   settle_initial_values(m);

   for (rt_nexus_t *n = m->nexuses; n != NULL; n = n->chain) {
      if (is_driven_vlog_net(n) || is_driven_vlog_var(n))
         deferq_do(&m->zeroq, async_zero_event, n);
   }

   tlab_reset(thread->tlab);   // No allocations can be live past here

   // The order is not defined by the standard but most models expect the
   // changes made by the initial procedures at time zero to be seen by
   // the combinational logic
   for (int i = 0; i < m->activeq.count; i++)
      deferq_do(&m->procq, m->activeq.tasks[i].fn, m->activeq.tasks[i].arg);
   m->activeq.count = 0;

   sdf_annotate_all(m);

   run_callbacks(m, END_OF_INITIALISATION);

   if (m->finish_reset)
      m->force_stop = true;
}

static void update_property(rt_model_t *m, rt_prop_t *prop)
{
   TRACE("update property %pi state %s", prop->name,
         trace_states(&prop->state));

   rt_wakeable_t *obj = &(prop->wakeable);

   if (obj->trigger != NULL && !run_trigger(m, obj->trigger))
      return;   // Filtered

   model_thread_t *thread = model_thread(m);
   assert(thread->tlab != NULL);

   thread->active_obj = obj;
   thread->active_scope = prop->scope;

   jit_scalar_t args[] = {
      { .pointer = *mptr_get(prop->privdata) ?: (void *)-1 },
      { .pointer = *mptr_get(prop->scope->privdata) },
      { .integer = -1 },
   };

   mask_clearall(&prop->newstate);
   prop->strong = false;

   size_t bit = -1;
   while (mask_iter(&prop->state, &bit)) {
      args[2].integer = bit;

      if (!jit_vfastcall(m->jit, prop->handle, args, ARRAY_LEN(args),
                         NULL, 0, thread->tlab))
         m->force_stop = true;
   }

   tlab_reset(thread->tlab);   // No allocations can be live past here

   thread->active_obj = NULL;
   thread->active_scope = NULL;

   TRACE("new state %s%s", trace_states(&prop->newstate),
         prop->strong ? " strong" : "");

   mask_copy(&prop->state, &prop->newstate);

   m->liveness |= prop->strong;
}

static void sched_event(rt_model_t *m, void **pending, rt_wakeable_t *obj)
{
   if (*pending == NULL)
      *pending = tag_pointer(obj, 1);
   else if (pointer_tag(*pending) == 1) {
      rt_wakeable_t *cur = untag_pointer(*pending, rt_wakeable_t);
      if (cur == obj)
         return;

      rt_pending_t *p = xmalloc_flex(sizeof(rt_pending_t), PENDING_MIN,
                                     sizeof(rt_wakeable_t *));
      p->max = PENDING_MIN;
      p->count = 2;
      p->wake[0] = cur;
      p->wake[1] = obj;

      *pending = tag_pointer(p, 0);
   }
   else {
      rt_pending_t *p = untag_pointer(*pending, rt_pending_t);

      // Inputs are never removed and there may be one for each process
      const int nsearch = obj->kind == W_INPUT ? 0 : p->count;

      for (int i = 0; i < nsearch; i++) {
         if (p->wake[i] == NULL || p->wake[i] == obj) {
            p->wake[i] = obj;
            return;
         }
      }

      if (p->count == p->max) {
         p->max = MAX(PENDING_MIN, p->max * 2);
         p = xrealloc_flex(p, sizeof(rt_pending_t), p->max,
                           sizeof(rt_wakeable_t *));
         *pending = tag_pointer(p, 0);
      }

      p->wake[p->count++] = obj;
   }
}

static void clear_event(rt_model_t *m, void **pending, rt_wakeable_t *obj)
{
   if (pointer_tag(*pending) == 1) {
      rt_wakeable_t *wake = untag_pointer(*pending, rt_wakeable_t);
      if (wake == obj)
         *pending = NULL;
   }
   else if (*pending != NULL) {
      rt_pending_t *p = untag_pointer(*pending, rt_pending_t);
      for (int i = 0; i < p->count; i++) {
         if (p->wake[i] == obj) {
            p->wake[i] = NULL;
            return;
         }
      }
   }
}

static rt_source_t *find_driver(rt_nexus_t *nexus, rt_proc_t *proc)
{
   // Try to find this process in the list of existing drivers
   for (rt_source_t *d = &(nexus->sources); d; d = d->chain_input) {
      if (d->tag == SOURCE_DRIVER && d->u.driver.proc == proc)
         return d;
   }

   return NULL;
}

static bool insert_transaction(rt_model_t *m, rt_nexus_t *nexus,
                               rt_source_t *source, waveform_t *w,
                               uint64_t when, uint64_t reject)
{
   waveform_t *last = &(source->u.driver.waveforms);
   waveform_t *it   = last->next;
   while (it != NULL && transaction_time(it) < when) {
      // If the current transaction is within the pulse rejection interval
      // and the value is different to that of the new transaction then
      // delete the current transaction
      assert(transaction_time(it) >= m->now);
      if (transaction_time(it) >= when - reject
          && !same_transaction(nexus, it, w)) {
         waveform_t *next = it->next;
         last->next = next;
         free_value(nexus, it->value);
         free_waveform(m, it);
         it = next;
      }
      else {
         last = it;
         it = it->next;
      }
   }
   last->next = w;

   // Delete all transactions later than this
   // We could remove this transaction from the deltaq as well but the
   // overhead of doing so is probably higher than the cost of waking
   // up for the empty event
   bool already_scheduled = false;
   for (waveform_t *next; it != NULL; it = next) {
      next = it->next;
      already_scheduled |= (transaction_time(it) == when);
      free_value(nexus, it->value);
      free_waveform(m, it);
   }

   return already_scheduled;
}

static void queue_waveform(rt_model_t *m, waveform_t *last, waveform_t *w)
{
   waveform_t *it = last->next;
   while (it != NULL && it->when <= w->when) {
      assert(it->when >= m->now);
      last = it;
      it = it->next;
   }
   w->next = last->next;
   last->next = w;
}

static bool will_observe_active(rt_nexus_t *n, const void *value, waveform_t *w)
{
   if (!cmp_bytes(value, value_ptr(n, &w->value), n->width * n->size))
      return true;

   if (n->flags & NET_F_EFFECTIVE)
      return true;

   return false;
}

static void sched_driver(rt_model_t *m, rt_nexus_t *n, uint64_t after,
                         uint64_t reject, const void *value, rt_proc_t *proc)
{
   if (after == 0 && (n->flags & NET_F_FAST_DRIVER)) {
      rt_source_t *d = &(n->sources);
      assert(n->n_sources == 1);

      waveform_t *w = &d->u.driver.waveforms;
      d->was_active = (w->when == m->now) && (n->active_delta == m->iteration);
      w->when = m->now;
      assert(w->next == NULL);

      rt_signal_t *signal = n->signal;
      rt_source_t *d0 = &(signal->nexus.sources);

      if (d->fastqueued)
         assert(m->next_is_delta);
      else if ((signal->shared.flags & NET_F_FAST_DRIVER) && d0->sigqueued) {
         assert(m->next_is_delta);
         d->fastqueued = 1;
      }
      else if (!will_observe_active(n, value, w)) {
         m->next_is_delta = true;
         n->active_delta = m->iteration + 1;
         return;
      }
      else if (signal->shared.flags & NET_F_FAST_DRIVER) {
         deferq_do(&m->driverq, async_fast_all_drivers, signal);
         m->next_is_delta = true;
         d0->sigqueued = 1;
         d->fastqueued = 1;
      }
      else {
         deferq_do(&m->driverq, async_fast_driver, d);
         m->next_is_delta = true;
         d->fastqueued = 1;
      }

      copy_value_ptr(n, &w->value, value);
   }
   else {
      rt_source_t *d = find_driver(n, proc);
      assert(d != NULL);

      if ((n->flags & NET_F_FAST_DRIVER) && d->fastqueued) {
         // A fast update to this driver is already scheduled
         waveform_t *w0 = alloc_waveform(m);
         w0->when  = m->now;
         w0->next  = NULL;
         w0->value = alloc_value(m, n);

         const uint8_t *prev = value_ptr(n, &(d->u.driver.waveforms.value));
         copy_value_ptr(n, &w0->value, prev);

         assert(d->u.driver.waveforms.next == NULL);
         d->u.driver.waveforms.next = w0;
      }

      n->flags &= ~NET_F_FAST_DRIVER;

      waveform_t *w = alloc_waveform(m);
      w->when  = m->now + after;
      w->next  = NULL;
      w->value = alloc_value(m, n);

      copy_value_ptr(n, &w->value, value);

      if (!insert_transaction(m, n, d, w, w->when, reject))
         deltaq_insert_driver(m, after, d);
   }
}

static void sched_disconnect(rt_model_t *m, rt_nexus_t *nexus, uint64_t after,
                             uint64_t reject, rt_proc_t *proc)
{
   rt_source_t *d = find_driver(nexus, proc);
   assert(d != NULL);

   const uint64_t when = m->now + after;

   // Need update_driver to clear disconnected flag
   nexus->flags &= ~NET_F_FAST_DRIVER;

   waveform_t *w = alloc_waveform(m);
   w->when = ~when;   // Use sign bit to represent null
   w->next = NULL;
   w->value.qword = 0;

   if (!insert_transaction(m, nexus, d, w, when, reject))
      deltaq_insert_driver(m, after, d);
}

static void async_watch_callback(rt_model_t *m, void *arg)
{
   rt_watch_t *w = arg;

   assert(w->wakeable.pending);
   w->wakeable.pending = false;

   if (w->wakeable.zombie)
      free(w);
   else
      (*w->fn)(m->now, w->signals[0], w, w->user_data);
}

static void async_timeout_callback(rt_model_t *m, void *arg)
{
   rt_callback_t *cb = arg;
   (*cb->fn)(m, cb->user);
   free(cb);
}

static void async_final_report(rt_model_t *m, void *arg)
{
   rt_proc_t *proc = arg;
   proc->fork->report = REPORT_NONE;
   async_run_process(m, proc);
}

static void defer_report(rt_model_t *m, rt_proc_t *proc)
{
   switch (proc->fork->report) {
   case REPORT_OBSERVED:
      proc->fork->report = REPORT_QUEUED;
      deferq_do(&m->observedq, async_run_process, proc);
      break;
   case REPORT_FINAL:
      deferq_do(&m->postponedq, async_final_report, proc);
      break;
   case REPORT_QUEUED:
      // Cannot be cancelled any more
      proc->fork->report = REPORT_NONE;
      deferq_do(&m->reactiveq, async_run_process, proc);
      break;
   default:
      should_not_reach_here();
   }

   set_pending(&proc->wakeable);
}

static void async_run_process(rt_model_t *m, void *arg)
{
   rt_proc_t *proc = arg;

   assert(proc->wakeable.pending);

   if (proc->wakeable.armed && proc->fork == NULL) {
      // The process is still in the list of its trigger so ignore the
      // events that happen while it runs
      run_armed_process(m, proc);
      proc->wakeable.pending = proc->wakeable.resumed;
      return;
   }

   proc->wakeable.pending = false;

   if (unlikely(proc->fork != NULL)) {
      if (proc->fork->killed) {
         free_process(m, proc);   // Terminated after it was woken
         return;
      }
      else if (proc->wakeable.zombie)
         return;   // The program has finished
      else if (proc->fork->report != REPORT_NONE) {
         defer_report(m, proc);
         return;
      }
   }

   run_process(m, proc);
}

static void async_update_property(rt_model_t *m, void *arg)
{
   rt_prop_t *prop = arg;

   assert(prop->wakeable.pending);
   prop->wakeable.pending = false;

   update_property(m, prop);
}

static bool heap_delete_proc_cb(uint64_t key, void *value, void *search)
{
   if (pointer_tag(value) != EVENT_PROCESS)
      return false;

   return untag_pointer(value, rt_proc_t) == search;
}

bool model_call_closure(rt_model_t *m, rt_scope_t *scope,
                        ffi_closure_t *closure)
{
   // Call a function from a phase callback on behalf of a scope

   model_thread_t *thread = model_thread(m);
   assert(thread->active_obj == NULL);
   assert(thread->tlab->alloc == 0);

   thread->active_scope = scope;

   jit_scalar_t arg = { .integer = 0 }, result;
   const bool ok =
      jit_call_closure(m->jit, closure, &result, arg, thread->tlab);
   if (!ok)
      m->force_stop = true;

   tlab_reset(thread->tlab);
   thread->active_scope = NULL;
   return ok;
}

static bool run_trigger(rt_model_t *m, rt_trigger_t *t)
{
   if (t->epoch == m->trigger_epoch)
      return t->result.integer != 0;   // Cached

   switch (t->kind) {
   case FUNC_TRIGGER:
      {
         tlab_t tlab = jit_null_tlab(m->jit);
         if (!jit_vfastcall(m->jit, t->handle, t->args, t->nargs,
                            &t->result, 1, &tlab))
            m->force_stop = true;

         TRACE("run trigger %p %pi ==> %"PRIi64, t,
               jit_get_name(m->jit, t->handle), t->result.integer);
      }
      break;

   case OR_TRIGGER:
      {
         rt_trigger_t *left = t->args[0].pointer;
         rt_trigger_t *right = t->args[1].pointer;
         t->result.integer = run_trigger(m, left) || run_trigger(m, right);

         TRACE("or trigger %p ==> %"PRIi64, t, t->result.integer);
      }
      break;

   case CMP_TRIGGER:
      {
         rt_signal_t *s = t->args[0].pointer;
         uint32_t offset = t->args[1].integer;
         int64_t right = t->args[2].integer;

#define COMPARE_SCALAR(type) do {                                       \
            const type *data = (type *)s->shared.data;                  \
            t->result.integer = (data[offset] == right);                \
      } while (0)

         FOR_ALL_SIZES(s->nexus.size, COMPARE_SCALAR);

         TRACE("cmp trigger %p ==> %"PRIi64, t, t->result.integer);
      }
      break;

   case LEVEL_TRIGGER:
      {
         rt_signal_t *s = t->args[0].pointer;
         uint32_t offset = t->args[1].integer;
         int32_t count = t->args[2].integer;

         t->result.integer = 0;

         rt_nexus_t *n = split_nexus(m, s, offset, count);
         for (; count > 0; n = n->chain) {
            if (n->last_event == m->now && n->event_delta == m->iteration) {
               t->result.integer = 1;
               break;
            }

            count -= n->width;
            assert(count >= 0);
         }

         TRACE("level trigger %pi+%d ==> %"PRIi64, tree_ident(s->where),
               offset, t->result.integer);
      }
      break;
   }

   t->epoch = m->trigger_epoch;

   return t->result.integer != 0;
}

static void procq_do(rt_model_t *m, rt_wakeable_t *obj, defer_fn_t fn,
                     void *arg)
{
   if (obj->postponed)
      deferq_do(&m->postponedq, fn, arg);
   else if (obj->reschedule)
      deferq_do(&m->reschedq, fn, arg);
   else if (obj->reactive)
      deferq_do(&m->reactiveq, fn, arg);
   else {
      deferq_do(&m->procq, fn, arg);
      m->next_is_delta |= m->blocking_update;
   }

   set_pending(obj);
}

static void wakeup_one(rt_model_t *m, rt_wakeable_t *obj)
{
   if (obj->pending)
      return;   // Already scheduled

   switch (obj->kind) {
   case W_INPUT:
      obj->pending = true;
      break;

   case W_PROC:
      {
         rt_proc_t *proc = container_of(obj, rt_proc_t, wakeable);
         TRACE("%s %sprocess %s", obj->reschedule ? "reschedule" : "wakeup",
               obj->postponed ? "postponed " : "", istr(proc->name));

         if (proc->wakeable.delayed) {
            // This process was already scheduled to run at a later
            // time so we need to delete it from the simulation queue
            heap_delete(m->eventq_heap, heap_delete_proc_cb, proc);
            proc->wakeable.delayed = false;
         }

         procq_do(m, obj, async_run_process, proc);
      }
      break;

   case W_PROPERTY:
      {
         rt_prop_t *prop = container_of(obj, rt_prop_t, wakeable);
         TRACE("wakeup property %s", istr(prop->name));
         procq_do(m, obj, async_update_property, prop);
      }
      break;

   case W_WATCH:
      {
         rt_watch_t *w = container_of(obj, rt_watch_t, wakeable);
         TRACE("wakeup %svalue change callback %p %s",
               obj->postponed ? "postponed " : "", w, debug_symbol_name(w->fn));

         assert(!w->wakeable.zombie);
         procq_do(m, obj, async_watch_callback, w);
      }
      break;

   case W_TRANSFER:
      {
         rt_transfer_t *t = container_of(obj, rt_transfer_t, wakeable);
         TRACE("wakeup signal transfer for %s",
               istr(tree_ident(t->target->signal->where)));

         procq_do(m, obj, async_transfer_signal, t);
      }
      break;

   case W_TRIGGER:
      {
         rt_trigger_t *t = container_of(obj, rt_trigger_t, wakeable);
         TRACE("wakeup trigger %p", t);

         if (!m->blocking_update) {
            deferq_do(&m->triggerq, async_run_trigger, t);
            set_pending(obj);
         }
         else if (t->level_only || run_trigger(m, t)) {
            t->count++;
            wakeup_all(m, &(t->pending));
         }
      }
      break;
   }
}

static rt_fork_t *get_fork(rt_proc_t *proc)
{
   if (proc->fork == NULL)
      proc->fork = xcalloc(sizeof(rt_fork_t));

   return proc->fork;
}

static void remove_child(rt_proc_t *proc)
{
   proc_list_t *list = &(proc->fork->parent->fork->children);

   int pos = 0;
   for (; list->items[pos] != proc; pos++)
      assert(pos + 1 < list->count);

   for (; pos + 1 < list->count; pos++)
      list->items[pos] = list->items[pos + 1];

   list->count--;
   proc->fork->parent = NULL;
}

static void end_handle(rt_model_t *m, rt_proc_t *proc, process_state_t state)
{
   if (proc->fork->handle == 0)
      return;

   rt_handle_t *h = AREF(m->handles, proc->fork->handle - 1);
   h->proc = NULL;
   h->state = state;
   proc->fork->handle = 0;

   while (h->queue->waiters != NULL)
      resume_waiter(m, h->queue, h->queue->waiters);
}

static void finish_handle(rt_model_t *m, rt_proc_t *proc)
{
   // The descendants can still be terminated with the handle of a process
   // that has finished, see 1800-2023 section 9.7

   rt_fork_t *f = proc->fork;
   const unsigned nth = f->handle ?: f->origin;
   if (nth == 0)
      return;

   if (f->handle != 0 && f->children.count > 0) {
      rt_handle_t *h = AREF(m->handles, nth - 1);
      h->origin = f->origin;
      h->root   = proc;
      while (h->root->fork->parent != NULL)
         h->root = h->root->fork->parent;
   }

   for (int i = 0; i < f->children.count; i++) {
      unsigned *p = &(f->children.items[i]->fork->origin);
      while (*p != 0 && *p != nth)
         p = &(AREF(m->handles, *p - 1)->origin);
      *p = nth;
   }

   end_handle(m, proc, PROCESS_FINISHED);
}

static void end_forked_process(rt_model_t *m, rt_proc_t *proc)
{
   // Called each time a process suspends if it takes part in a fork

   rt_fork_t *f = proc->fork;
   if (f->killed) {
      free_process(m, proc);   // Terminated by itself
      return;
   }
   else if (!f->done)
      return;

   TRACE("forked process %s has finished", istr(proc->name));

   finish_handle(m, proc);

   rt_proc_t *parent = f->parent;
   remove_child(proc);

   // The disable fork statement also applies to the descendants of
   // processes which have finished, see 1800-2023 section 9.6.3
   for (int i = 0; i < f->children.count; i++) {
      rt_proc_t *child = f->children.items[i];
      child->fork->parent = parent;
      child->fork->adopted = true;
      child->fork->orphan = true;
      if (child->fork->block == 0)
         child->fork->block = f->block;   // Ends with the enclosing block
      APUSH(parent->fork->children, child);
   }
   ACLEAR(f->children);

   rt_join_t *join = f->join;
   if (join->remaining > 0 && --(join->remaining) == 0
       && join->waiter != NULL) {
      join->waiter->fork->keep = true;   // Not an event control
      wakeup_one(m, &(join->waiter->wakeable));
      join->waiter = NULL;
   }

   free_process(m, proc);

   if (parent->fork->waiting) {
      for (int i = 0; i < parent->fork->children.count; i++) {
         if (!parent->fork->children.items[i]->fork->adopted)
            return;
      }

      parent->fork->waiting = false;
      wakeup_one(m, &(parent->wakeable));
   }
}

static void kill_process(rt_model_t *m, rt_proc_t *proc)
{
   TRACE("terminate forked process %s", istr(proc->name));

   rt_fork_t *f = proc->fork;
   while (f->children.count > 0)
      kill_process(m, f->children.items[f->children.count - 1]);

   remove_child(proc);
   end_handle(m, proc, PROCESS_KILLED);

   if (proc->wakeable.delayed)
      heap_delete(m->eventq_heap, heap_delete_proc_cb, proc);

   if (f->armed != NULL)
      clear_event(m, &(f->armed->pending), &(proc->wakeable));

   if (f->queue != NULL)
      leave_queue(m, proc);

   f->killed = true;

   // Otherwise freed when removed from the queue or when it returns
   if (!proc->wakeable.pending
       && model_thread(m)->active_obj != &(proc->wakeable))
      free_process(m, proc);
}

static void flush_reports(rt_model_t *m, rt_proc_t *proc)
{
   // The assertions are evaluated again after the process resumes so the
   // reports which have not matured are cancelled

   rt_fork_t *f = proc->fork;
   if (f->keep) {
      f->keep = false;
      return;
   }

   for (int i = f->children.count - 1; i >= 0; i--) {
      rt_proc_t *child = f->children.items[i];
      if (child->fork->report != REPORT_NONE && !child->fork->orphan)
         kill_process(m, child);
   }
}

static void kill_static_process(rt_model_t *m, rt_proc_t *p)
{
   rt_fork_t *f = get_fork(p);
   while (f->children.count > 0)
      kill_process(m, f->children.items[f->children.count - 1]);

   end_handle(m, p, PROCESS_KILLED);

   if (p->wakeable.delayed) {
      heap_delete(m->eventq_heap, heap_delete_proc_cb, p);
      p->wakeable.delayed = false;
   }

   if (f->armed != NULL)
      clear_event(m, &(f->armed->pending), &(p->wakeable));

   if (f->queue != NULL)
      leave_queue(m, p);

   p->wakeable.zombie = true;
}

static void kill_descendants(rt_model_t *m, rt_proc_t *p, unsigned nth)
{
   // Those of a process which has finished have another parent now

   for (int i = p->fork->children.count - 1; i >= 0; i--) {
      rt_proc_t *child = p->fork->children.items[i];
      unsigned origin = child->fork->origin;
      while (origin != 0 && origin != nth)
         origin = AREF(m->handles, origin - 1)->origin;

      if (origin == nth)
         kill_process(m, child);
      else
         kill_descendants(m, child, nth);
   }
}

static bool kill_handle(rt_model_t *m, rt_handle_t *h)
{
   // Returns true if the active process was terminated too

   rt_proc_t *p = h->proc, *active = get_active_proc();
   if (p == NULL && h->root == NULL)
      return false;

   rt_proc_t *parent = p != NULL ? p->fork->parent : NULL;
   if (p == NULL)
      kill_descendants(m, h->root, h - m->handles.items + 1);
   else if (parent == NULL)
      kill_static_process(m, p);
   else {
      rt_join_t *join = p->fork->join;
      if (join != NULL)
         join->refs++;

      kill_process(m, p);

      // The parent does not wait for this process any more
      if (join != NULL) {
         if (join->remaining > 0 && --(join->remaining) == 0
             && join->waiter != NULL) {
            join->waiter->fork->keep = true;
            wakeup_one(m, &(join->waiter->wakeable));
            join->waiter = NULL;
         }

         if (--(join->refs) == 0)
            free(join);
      }

      if (parent->fork->waiting) {
         bool more = false;
         for (int i = 0; i < parent->fork->children.count; i++)
            more |= !parent->fork->children.items[i]->fork->adopted;

         if (!more) {
            parent->fork->waiting = false;
            wakeup_one(m, &(parent->wakeable));
         }
      }
   }

   return active != NULL
      && (active->wakeable.zombie
          || (active->fork != NULL && active->fork->killed));
}

static void kill_program(rt_model_t *m, rt_scope_t *s)
{
   for (int i = 0; i < s->procs.count; i++) {
      rt_proc_t *p = s->procs.items[i];
      if (!p->wakeable.reactive || p->wakeable.zombie)
         continue;

      while (p->fork->children.count > 0)
         kill_process(m, p->fork->children.items[p->fork->children.count - 1]);

      if (p->wakeable.delayed) {
         heap_delete(m->eventq_heap, heap_delete_proc_cb, p);
         p->wakeable.delayed = false;
      }

      if (p->fork->armed != NULL)
         clear_event(m, &(p->fork->armed->pending), &(p->wakeable));

      p->wakeable.zombie = true;
   }

   for (int i = 0; i < s->children.count; i++) {
      rt_scope_t *c = s->children.items[i];
      if (c->kind == SCOPE_INSTANCE && program_scope(c) == program_scope(s))
         kill_program(m, c);
   }
}

static void end_program(rt_model_t *m, rt_scope_t *s)
{
   if (s->n_initial == 0)
      return;   // Not in a program

   TRACE("program %s has finished", istr(s->name));

   s->n_initial = 0;
   kill_program(m, s);

   if (--(m->n_programs) == 0) {
      // Same as a call of the $finish task
      jit_msg(NULL, DIAG_NOTE, "simulation finished as all programs have "
              "reached their end");
      m->force_stop = true;
   }
}

static void wakeup_all(rt_model_t *m, void **pending)
{
   if (pointer_tag(*pending) == 1) {
      rt_wakeable_t *wake = untag_pointer(*pending, rt_wakeable_t);
      wakeup_one(m, wake);
   }
   else if (*pending != NULL) {
      rt_pending_t *p = untag_pointer(*pending, rt_pending_t);
      for (int i = 0; i < p->count; i++) {
         if (p->wake[i] != NULL)
            wakeup_one(m, p->wake[i]);
      }
   }
}

static void notify_event(rt_model_t *m, rt_nexus_t *n)
{
   n->last_event = m->now;
   n->event_delta = m->iteration;

   // Triggers run synchronously in blocking update phase
   m->trigger_epoch += m->blocking_update;

   if (n->flags & NET_F_CACHE_EVENT)
      n->signal->shared.flags |= SIG_F_EVENT_FLAG;

   wakeup_all(m, &(n->pending));
}

static void queue_nonblocking(rt_model_t *m, rt_nexus_t *n, const void *value)
{
   // Update the nexus in the next non-blocking assignment region

   rt_source_t *src = get_pseudo_source(m, n, SOURCE_DEPOSIT);

   waveform_t *w = alloc_waveform(m);
   w->when  = m->now;
   w->next  = NULL;
   w->value = alloc_value(m, n);

   copy_value_ptr(n, &w->value, value);

   queue_waveform(m, &src->u.pseudo.waveforms, w);

   n->flags &= ~NET_F_SKIPPED;
   n->flags |= NET_F_NONBLOCK;

   deferq_do(&m->nonblockq, async_pseudo_source, src);
}

static bool is_settled(rt_nexus_t *n)
{
   // A non-blocking assignment of the current value has no effect unless
   // another assignment to the same nexus is queued.  If the value is
   // changed later in this time step then the assignment is queued by
   // restore_skipped.

   if (n->flags & (NET_F_FORCED | NET_F_EFFECTIVE | NET_F_NONBLOCK
                   | NET_F_PENDING))
      return false;
   else if (n->outputs != NULL)
      return false;
   else if (n->n_sources > 1)
      return false;
   else if (n->n_sources == 1
            && (n->sources.tag != SOURCE_DEPOSIT
                || n->sources.u.pseudo.waveforms.next != NULL))
      return false;

   return true;
}

static bool can_skip_nonblocking(rt_nexus_t *n, const void *value)
{
   return is_settled(n)
      && cmp_bytes(nexus_effective(n), value, n->size * n->width);
}

static inline void skip_nonblocking(rt_model_t *m, rt_nexus_t *n)
{
   if (!(n->flags & NET_F_SKIPPED)) {
      n->flags |= NET_F_SKIPPED;
      deferq_do(&m->skippedq, NULL, n);
   }
}

static inline void restore_skipped(rt_model_t *m, rt_nexus_t *n)
{
   // Called before the effective value changes
   if (unlikely(n->flags & NET_F_SKIPPED))
      queue_nonblocking(m, n, nexus_effective(n));
}

static void clear_skipped(rt_model_t *m)
{
   // Start of the non-blocking assignment region

   for (int i = 0; i < m->skippedq.count; i++) {
      rt_nexus_t *n = m->skippedq.tasks[i].arg;
      n->flags &= ~NET_F_SKIPPED;
   }

   m->skippedq.count = 0;
}

static bool repeat_updates(rt_model_t *m, rt_idle_t *idle)
{
   // The body would assign the same values to the same nexuses as in the
   // last run.  Leave each nexus in the state that would have been the
   // result or return false if one of the assignments has an effect now.

   for (int i = 0; i < idle->count; i++) {
      if (i + PREFETCH_AHEAD < idle->count) {
         void *ahead = idle->updates[i + PREFETCH_AHEAD];
         rt_nexus_t *next = untag_pointer(ahead, rt_nexus_t);
         prefetch_write(&(next->event_delta));
         prefetch_read(&(next->sources));
      }

      rt_nexus_t *n = untag_pointer(idle->updates[i], rt_nexus_t);
      if (pointer_tag(idle->updates[i]) == UPDATE_NONBLOCK) {
         if (!is_settled(n))
            return false;
      }
      else if (n->flags & (NET_F_FORCED | NET_F_PENDING))
         return false;
   }

   for (int i = 0; i < idle->count; i++) {
      if (pointer_tag(idle->updates[i]) == UPDATE_NONBLOCK)
         skip_nonblocking(m, untag_pointer(idle->updates[i], rt_nexus_t));
   }

   return true;
}

static void run_recorded(rt_model_t *m, rt_proc_t *proc)
{
   rt_idle_t *idle = proc->idle;
   idle->input.pending = false;
   idle->count = 0;

   // The first run ends at the event control before the body
   idle->quiet = idle->started;
   idle->started = true;

   // Assignments that do not change the value must be recorded too
   tlab_t *tlab = proc->tlab ?: model_thread(m)->tlab;
   tlab->recording = true;

   m->recorder = idle;
   run_process(m, proc);
   m->recorder = NULL;

   tlab->recording = false;

   if (m->force_stop)
      idle->quiet = false;   // May have failed
}

static void check_idle_process(rt_model_t *m, rt_proc_t *proc)
{
   // Run the process although it is idle to verify that nothing happens

   rt_idle_t *idle = proc->idle, last = *idle;
   idle->max = 0;
   idle->updates = NULL;

   const unsigned procq = m->procq.count, nonblockq = m->nonblockq.count;
   const size_t events = heap_size(m->eventq_heap);

   run_recorded(m, proc);

   if (m->force_stop)
      ;   // Interrupted
   else if (!idle->quiet || idle->input.pending || idle->count != last.count
            || m->procq.count != procq || m->nonblockq.count != nonblockq
            || heap_size(m->eventq_heap) != events
            || (last.count > 0
                && memcmp(idle->updates, last.updates,
                          last.count * sizeof(void *)) != 0))
      fatal_trace("idle process %s has an effect at %s+%d",
                  istr(proc->name), trace_time(m->now), m->iteration);

   free(last.updates);
}

static void run_armed_process(rt_model_t *m, rt_proc_t *proc)
{
   // The process always waits at the same event control and has no other
   // state, so if nothing has changed since a run that had no effect
   // then the result will be the same again

   rt_idle_t *idle = proc->idle;

   if (idle == NULL)
      run_process(m, proc);
   else if (!idle->quiet || idle->input.pending
            || unlikely(jit_debug_hooks > 0 || __trace_on)
            || !repeat_updates(m, idle)) {
      if (++(idle->busy) % IDLE_RETRY == 0 || idle->busy < IDLE_RETRY)
         run_recorded(m, proc);
      else {
         // Avoid the cost of the recording if this is never idle
         idle->input.pending = true;
         run_process(m, proc);
      }
   }
   else {
      idle->busy = 0;

      if (unlikely(m->idle_skip == IDLE_CHECK))
         check_idle_process(m, proc);
   }
}

////////////////////////////////////////////////////////////////////////////////
// Concurrent assertions

static void save_samples(rt_model_t *m, rt_nexus_t *n)
{
   // Called before the first change of a signal in this time step

   rt_samples_t *sm = hash_get(m->samples, n->signal);
   assert(sm != NULL);

   memcpy(sm->values + n->offset, nexus_effective(n), n->size * n->width);
}

static inline void keep_samples(rt_model_t *m, rt_nexus_t *n)
{
   // The default sampled value is used at time zero

   if (unlikely(n->flags & NET_F_SAMPLED) && n->last_event != m->now
       && m->now > 0)
      save_samples(m, n);
}

static void watch_samples(rt_model_t *m, sig_shared_t *ss, bool is_net)
{
   // The expressions of a concurrent assertion use the values from before
   // the current time step, see 1800-2023 section 16.5.1

   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   if (m->samples == NULL)
      m->samples = hash_new(64);
   else if (hash_get(m->samples, s) != NULL)
      return;

   rt_samples_t *sm = xmalloc_flex(sizeof(rt_samples_t), ss->size, 1);
   sm->chain = m->all_samples;
   m->all_samples = sm;

   if (is_net)
      memset(sm->values, LOGIC_X, ss->size);
   else
      memcpy(sm->values, ss->data, ss->size);

   rt_nexus_t *n = &(s->nexus);
   for (unsigned i = 0; i < s->n_nexus; i++, n = n->chain)
      n->flags |= NET_F_SAMPLED;

   hash_put(m->samples, s, sm);
}

static uint8_t *get_samples(rt_model_t *m, sig_shared_t *ss,
                            uint8_t *data, int64_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   assert(s->nexus.flags & NET_F_SAMPLED);

   const size_t first = data - ss->data, last = first + count * s->nexus.size;

   bool changed = m->now == 0;
   rt_nexus_t *n = &(s->nexus);
   for (unsigned i = 0; i < s->n_nexus && !changed; i++, n = n->chain) {
      if (n->offset >= last)
         break;
      else if (n->offset + n->size * n->width > first)
         changed = n->last_event == m->now;
   }

   if (!changed)
      return data;

   rt_samples_t *sm = hash_get(m->samples, s);
   assert(sm != NULL);

   if (m->now > 0) {
      n = &(s->nexus);
      for (unsigned i = 0; i < s->n_nexus; i++, n = n->chain) {
         if (n->offset >= last)
            break;
         else if (n->last_event != m->now)
            save_samples(m, n);
      }
   }

   return sm->values + first;
}

static const char *check_name(rt_check_t *c)
{
   static __thread char buf[128];

   const char *what = "assertion";
   switch (SVA_KIND(c->flags)) {
   case SVA_ASSUME: what = "assumption"; break;
   case SVA_COVER:  what = "cover property"; break;
   }

   // The name is generated if there is no label
   const char *name = istr(vlog_ident(c->where));
   if (strchr(name, '#') == NULL)
      checked_sprintf(buf, sizeof(buf), "%s %.80s", what, name);
   else
      checked_sprintf(buf, sizeof(buf), "%s", what);

   return buf;
}

static rt_check_t *new_check(rt_model_t *m, object_t *where, unsigned flags)
{
   rt_check_t *c = xcalloc(sizeof(rt_check_t));
   c->prop  = sva_new();
   c->where = vlog_from_object(where);
   c->scope = get_active_scope(m);
   c->proc  = get_active_proc();
   c->flags = flags;

   if (m->checks == NULL)
      m->check_map = hash_new(64);
   else
      c->chain = m->checks;
   m->checks = c;

   c->next = hash_get(m->check_map, c->scope);
   hash_put(m->check_map, c->scope, c);

   return c;
}

static void resume_check(rt_model_t *m, rt_check_t *c, deferq_t *dq)
{
   // Run the process again in a later region of this time step.  It may
   // still be in the list of its trigger so must not test for the event.

   c->proc->wakeable.resumed = true;
   c->proc->wakeable.pending = true;
   deferq_do(dq, async_run_process, c->proc);
}

static bool start_step(rt_model_t *m, rt_check_t *c)
{
   if (!sva_step(c->prop, m->now, !c->off)) {
      LOCAL_TEXT_BUF tb = tb_new();
      get_instance_name(c->scope, tb);

      diag_t *d = diag_new(DIAG_ERROR, vlog_loc(c->where));
      diag_printf(d, "%s in instance %s has too many states and is not "
                  "checked any more", check_name(c), tb_get(tb));
      emit_vhdl_diag(d, SEVERITY_ERROR);

      sva_kill(c->prop);
      c->dead = true;
      return false;
   }

   const sva_result_t *list;
   const unsigned count = sva_results(c->prop, &list);
   for (unsigned i = 0; i < count; i++) {
      if (!list[i].pass || SVA_KIND(c->flags) == SVA_COVER
          || (c->flags & SVA_HAS_PASS))
         return true;
   }

   return false;
}

static bool step_check(rt_model_t *m, rt_check_t *c)
{
   // The disable condition is tested in the observed region but nothing
   // else depends on the time as the values are sampled: only wait for
   // this region if there is a result

   if (c->dead)
      return false;
   else if (c->disabled)
      c->stage = CHECK_LATE;
   else if (start_step(m, c))
      c->stage = CHECK_RESULTS;
   else
      return false;

   resume_check(m, c, &m->observedq);
   return true;
}

static void report_failure(rt_model_t *m, rt_check_t *c,
                           const sva_result_t *r)
{
   if (SVA_KIND(c->flags) == SVA_COVER)
      return;   // The property could not be covered

   const loc_t *loc = vlog_loc(c->where);

   LOCAL_TEXT_BUF tb = tb_new();
   tb_printf(tb, "%s failed in instance ", check_name(c));
   get_instance_name(c->scope, tb);
   tb_printf(tb, " at %s:%d", loc_file_str(loc), loc->first_line);

   if (r->start != m->now) {
      char buf[64];
      fmt_time_r(buf, sizeof(buf), r->start, "");
      tb_printf(tb, ", started at %s", buf);
   }

   if (r->count > 1)
      tb_printf(tb, " (%u attempts)", r->count);

   x_assert_fail((const uint8_t *)tb_get(tb), tb_len(tb), SEVERITY_ERROR,
                 0, 0, 0, vlog_to_object(c->where));
}

static bool commit_check(rt_model_t *m, rt_check_t *c)
{
   // Called in the observed region, true if the process must execute
   // statements of the action block in the reactive region

   const check_stage_t stage = c->stage;
   c->stage = CHECK_IDLE;
   c->n_pass = c->n_fail = 0;

   if (c->disabled || (stage == CHECK_LATE && !start_step(m, c)))
      return false;

   const sva_result_t *list;
   const unsigned count = sva_results(c->prop, &list);
   for (unsigned i = 0; i < count; i++) {
      if (list[i].pass) {
         c->matches += list[i].count;
         if ((c->flags & SVA_HAS_PASS) && !c->no_pass)
            c->n_pass = list[i].count;
      }
      else if (c->no_fail)
         continue;
      else if (c->flags & SVA_HAS_FAIL)
         c->n_fail = list[i].count;
      else
         report_failure(m, c, &(list[i]));
   }

   if (c->n_pass == 0 && c->n_fail == 0)
      return false;

   resume_check(m, c, &m->reactiveq);
   return true;
}

static sva_action_t next_action(rt_check_t *c)
{
   if (c->n_fail > 0) {
      c->n_fail--;
      return SVA_FAIL;
   }
   else if (c->n_pass > 0) {
      c->n_pass--;
      return SVA_PASS;
   }
   else
      return SVA_NONE;
}

static void disable_check(rt_model_t *m, object_t *where, bool disable)
{
   vlog_node_t v = vlog_from_object(where);
   rt_check_t *c = NULL;
   if (m->checks != NULL)
      c = hash_get(m->check_map, get_active_scope(m));

   while (c != NULL && vlog_ident(c->where) != vlog_ident(v))
      c = c->next;

   if (c == NULL)
      return;   // There was a warning that it is not checked

   // This also discards results from the same time step unless the
   // observed region has started
   if ((c->disabled = disable))
      sva_kill(c->prop);
}

static bool in_scope(rt_scope_t *s, ident_t name, const char *path, size_t len,
                     int64_t levels)
{
   // True if the path is the name of an assertion in this scope or of a
   // scope around it which is not further away than the number of levels

   LOCAL_TEXT_BUF tb = tb_new();
   if (name != NULL) {
      tb_istr(tb, s->name);
      tb_append(tb, '.');
      tb_istr(tb, name);

      if (tb_len(tb) == len && strncasecmp(tb_get(tb), path, len) == 0)
         return true;
   }

   for (int64_t i = 1; s != NULL && s->kind == SCOPE_INSTANCE;
        s = s->parent, i++) {
      if (levels != 0 && i > levels)
         break;

      const char *str = istr(s->name);
      if (strlen(str) == len && strncasecmp(str, path, len) == 0)
         return true;
   }

   return false;
}

static bool control_scope(rt_model_t *m, int64_t op, int64_t levels,
                          const char *path, size_t len)
{
   bool found = false;
   for (rt_check_t *c = m->checks; c != NULL; c = c->chain) {
      if (path != NULL
          && !in_scope(c->scope, vlog_ident(c->where), path, len, levels))
         continue;

      found = true;

      switch (op) {
      case SVA_CONTROL_KILL:
         sva_kill(c->prop);
         // Fall-through
      case SVA_CONTROL_OFF:      c->off = true; break;
      case SVA_CONTROL_ON:       c->off = false; break;
      case SVA_CONTROL_PASS_ON:  c->no_pass = false; break;
      case SVA_CONTROL_PASS_OFF: c->no_pass = true; break;
      case SVA_CONTROL_FAIL_ON:  c->no_fail = false; break;
      case SVA_CONTROL_FAIL_OFF: c->no_fail = true; break;
      }
   }

   return found;
}

static bool control_name(rt_model_t *m, int64_t op, int64_t levels,
                         const char *name)
{
   // The name is that of a scope or an assertion and is searched upwards

   for (rt_scope_t *s = get_active_scope(m); s != NULL; s = s->parent) {
      LOCAL_TEXT_BUF tb = tb_new();
      tb_istr(tb, s->name);
      tb_append(tb, '.');
      tb_cat(tb, name);

      if (control_scope(m, op, levels, tb_get(tb), tb_len(tb)))
         return true;
   }

   return false;
}

static void control_checks(rt_model_t *m, vlog_node_t v)
{
   // Assertion control tasks, see 1800-2023 section 20.11

   if (m->checks == NULL)
      return;

   int64_t arg = 0;
   vlog_get_const(vlog_param(v, 0), &arg);

   const int64_t op = arg & 0xff, levels = arg >> 8;

   const int nparams = vlog_params(v);
   if (nparams == 1)
      control_scope(m, op, levels, NULL, 0);

   for (int i = 1; i < nparams; i++) {
      number_t n = vlog_number(vlog_param(v, i));

      LOCAL_TEXT_BUF tb = tb_new();
      for (int j = number_width(n) / 8 - 1; j >= 0; j--)
         tb_append(tb, number_byte(n, j));

      if (!control_name(m, op, levels, tb_get(tb)))
         jit_msg(vlog_loc(v), DIAG_WARN, "no concurrent assertion which is "
                 "checked in %s", tb_get(tb));
   }
}

static void report_covers(rt_model_t *m)
{
   // Print the number of matches of the cover properties at the end of the
   // simulation

   unsigned total = 0, matched = 0;
   LOCAL_TEXT_BUF tb = tb_new();
   for (rt_check_t *c = m->checks; c != NULL; c = c->chain) {
      if (SVA_KIND(c->flags) != SVA_COVER || c->dead)
         continue;

      total++;
      if (c->matches > 0)
         matched++;
   }

   if (total == 0)
      return;

   diag_t *d = diag_new(DIAG_NOTE, NULL);
   diag_printf(d, "%u of %u cover properties matched", matched, total);

   // The list starts with the last one
   rt_check_t **order LOCAL = xmalloc_array(total, sizeof(rt_check_t *));
   unsigned pos = total;
   for (rt_check_t *c = m->checks; c != NULL; c = c->chain) {
      if (SVA_KIND(c->flags) == SVA_COVER && !c->dead)
         order[--pos] = c;
   }

   for (unsigned i = 0; i < total && i < MAX_COVER_LINES; i++) {
      rt_check_t *c = order[i];
      tb_rewind(tb);
      get_instance_name(c->scope, tb);
      diag_printf(d, "\n%s at %s:%d in instance %s: %"PRIu64, check_name(c),
                  loc_file_str(vlog_loc(c->where)),
                  vlog_loc(c->where)->first_line, tb_get(tb), c->matches);
   }

   if (total > MAX_COVER_LINES)
      diag_printf(d, "\nand %u others", total - MAX_COVER_LINES);

   diag_emit(d);
}

static void free_checks(rt_model_t *m)
{
   for (rt_check_t *c = m->checks, *tmp; c != NULL; c = tmp) {
      tmp = c->chain;
      sva_free(c->prop);
      free(c);
   }

   if (m->check_map != NULL)
      hash_free(m->check_map);

   for (rt_samples_t *sm = m->all_samples, *tmp; sm != NULL; sm = tmp) {
      tmp = sm->chain;
      free(sm);
   }

   if (m->samples != NULL)
      hash_free(m->samples);
}

static void put_effective(rt_model_t *m, rt_nexus_t *n, const void *value)
{
   TRACE("update %s effective value %s", trace_nexus(n), fmt_nexus(n, value));

   unsigned char *eff = nexus_effective(n);
   unsigned char *last = nexus_last_value(n);

   const size_t valuesz = n->size * n->width;

   n->active_delta = m->iteration;

   if (!cmp_bytes(eff, value, valuesz)) {
      restore_skipped(m, n);
      keep_samples(m, n);
      copy2(last, eff, value, valuesz);
      notify_event(m, n);
   }
}

static void enqueue_effective(rt_model_t *m, rt_nexus_t *n)
{
   if (n->flags & NET_F_PENDING)
      return;

   set_slow_flag(n, NET_F_PENDING);
   heap_insert(m->effective_heap, MAX_RANK - n->rank, n);
}

static void update_effective(rt_model_t *m, rt_nexus_t *n)
{
   n->active_delta = m->iteration;
   n->flags &= ~NET_F_PENDING;

   calculate_effective_value(m, n);

   if (n->n_sources > 0) {
      for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
         if (s->tag != SOURCE_PORT)
            continue;
         else if (s->u.port.input->flags & NET_F_INOUT)
            enqueue_effective(m, s->u.port.input);
      }
   }
}

static void put_driving(rt_model_t *m, rt_nexus_t *n, const void *value)
{
   if (n->flags & NET_F_EFFECTIVE) {
      TRACE("update %s driving value %s", trace_nexus(n), fmt_nexus(n, value));

      memcpy(nexus_driving(n), value, n->size * n->width);

      n->flags &= ~NET_F_HAS_INITIAL;

      // May have been updated already by another conversion
      enqueue_effective(m, n);
   }
   else
      put_effective(m, n, value);
}

static void defer_driving_update(rt_model_t *m, rt_nexus_t *n)
{
   if (n->flags & NET_F_PENDING)
      return;

   TRACE("defer %s driving value update", trace_nexus(n));
   heap_insert(m->driving_heap, n->rank, n);
   set_slow_flag(n, NET_F_PENDING);
}

static void update_driving(rt_model_t *m, rt_nexus_t *n, bool safe)
{
   if (n->n_sources == 1 || safe) {
      n->active_delta = m->iteration;
      n->flags &= ~NET_F_PENDING;

      calculate_driving_value(m, n);

      // Update output ports if the effective value must be calculated
      // separately or there was an event on this signal
      const bool update_output_ports = !!(n->flags & NET_F_EFFECTIVE)
         || (n->event_delta == m->iteration && n->last_event == m->now);

      for (rt_source_t *o = n->outputs; o; o = o->chain_output) {
         switch (o->tag) {
         case SOURCE_PORT:
            if (update_output_ports)
               update_driving(m, o->u.port.output, false);
            break;
         case SOURCE_ACTIVE:
            wakeup_one(m, o->u.wakeable);
            break;
         default:
            should_not_reach_here();
         }
      }
   }
   else
      defer_driving_update(m, n);
}

static void update_driver(rt_model_t *m, rt_nexus_t *n, rt_source_t *source)
{
   waveform_t *w_now  = &(source->u.driver.waveforms);
   waveform_t *w_next = w_now->next;

   if (likely(w_next != NULL && w_next->when == m->now)) {
      free_value(n, w_now->value);
      *w_now = *w_next;
      free_waveform(m, w_next);
      source->disconnected = 0;
      update_driving(m, n, false);
   }
   else if (unlikely(w_next != NULL && w_next->when == ~m->now)) {
      // Disconnect source due to null transaction
      free_value(n, w_now->value);
      *w_now = *w_next;
      free_waveform(m, w_next);
      source->disconnected = 1;
      update_driving(m, n, false);
   }
}

static void fast_update_driver(rt_model_t *m, rt_nexus_t *nexus)
{
   rt_source_t *src = &(nexus->sources);

   if (likely(nexus->flags & NET_F_FAST_DRIVER)) {
      // Preconditions for fast driver updates
      assert(nexus->n_sources == 1);
      assert(src->tag == SOURCE_DRIVER);
      assert(src->u.driver.waveforms.next == NULL);

      update_driving(m, nexus, false);
   }
   else
      update_driver(m, nexus, src);

   assert(src->fastqueued);
   src->fastqueued = 0;
}

static void fast_update_all_drivers(rt_model_t *m, rt_signal_t *signal)
{
   assert(signal->shared.flags & NET_F_FAST_DRIVER);

   rt_nexus_t *n = &(signal->nexus);
   assert(n->sources.sigqueued);
   n->sources.sigqueued = 0;

   int count = 0;
   for (int i = 0; i < signal->n_nexus; i++, n = n->chain) {
      if (n->sources.fastqueued) {
         fast_update_driver(m, n);
         count++;
      }
   }

   if (count < signal->n_nexus >> 1) {
      // Unlikely to be worth the iteration cost
      signal->shared.flags &= ~NET_F_FAST_DRIVER;
   }
}

static void update_pseudo_source(rt_model_t *m, rt_source_t *src)
{
   assert(src->tag == SOURCE_FORCING || src->tag == SOURCE_DEPOSIT);

   rt_nexus_t *n = src->u.pseudo.nexus;
   waveform_t *w_now = &(src->u.pseudo.waveforms);

   n->flags &= ~NET_F_NONBLOCK;

   if (w_now->next != NULL && w_now->next->when == m->now) {
      waveform_t *w_next = w_now->next;
      free_value(n, w_now->value);
      *w_now = *w_next;
      free_waveform(m, w_next);
      src->disconnected = 0;
   }
   else {
      assert(w_now->next == NULL || w_now->next->when > m->now);
      src->disconnected = !(n->flags & NET_F_FORCED);
      w_now->when = m->now;
   }

   if (src->tag == SOURCE_DEPOSIT && (n->flags & NET_F_FORCED)) {
      src->disconnected = 1;
      return;
   }

   update_driving(m, n, false);
}

static void async_update_driver(rt_model_t *m, void *arg)
{
   rt_source_t *src = arg;
   update_driver(m, src->u.driver.nexus, src);
}

static void async_fast_driver(rt_model_t *m, void *arg)
{
   rt_source_t *src = arg;
   fast_update_driver(m, src->u.driver.nexus);
}

static void async_fast_all_drivers(rt_model_t *m, void *arg)
{
   rt_signal_t *signal = arg;
   fast_update_all_drivers(m, signal);
}

static void async_pseudo_source(rt_model_t *m, void *arg)
{
   rt_source_t *src = arg;
   update_pseudo_source(m, src);
}

static inline bool has_simple_driver(rt_nexus_t *n)
{
   // True if the only source is a driver which gives the driving value
   // without a resolution function and this is also the effective value

   if (n->n_sources != 1 || (n->flags & (NET_F_SWITCH | NET_F_EFFECTIVE)))
      return false;
   else if (n->sources.tag != SOURCE_DRIVER || n->sources.disconnected)
      return false;

   return (n->flags & NET_F_R_IDENT) || n->signal->resolution == NULL;
}

static void put_driver(rt_model_t *m, rt_nexus_t *n, int count,
                       const void *values, rt_proc_t *proc)
{
   const char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      rt_source_t *d = find_driver(n, proc);
      assert(d != NULL);

      // Delete any pending transactions
      for (waveform_t *it = d->u.driver.waveforms.next, *tmp = it;
           it != NULL; it = tmp) {
         tmp = it->next;
         free_value(n, it->value);
         free_waveform(m, it);
      }
      d->u.driver.waveforms.next = NULL;

      copy_value_ptr(n, &d->u.driver.waveforms.value, vptr);

      d->u.driver.waveforms.when = m->now;
      n->active_delta = m->iteration;

      if (has_simple_driver(n))
         put_effective(m, n, vptr);
      else
         calculate_driving_value(m, n);

      for (rt_source_t *o = n->outputs; o; o = o->chain_output) {
         switch (o->tag) {
         case SOURCE_PORT:
            defer_driving_update(m, o->u.port.output);
            m->next_is_delta = true;
            break;
         case SOURCE_ACTIVE:
            wakeup_one(m, o->u.wakeable);
            break;
         default:
            should_not_reach_here();
         }
      }

      vptr += n->size * n->width;
   }
}

static void update_switch_end(rt_model_t *m, rt_nexus_t *n)
{
   n->active_delta = m->iteration;

   calculate_driving_value(m, n);

   for (rt_source_t *o = n->outputs; o; o = o->chain_output) {
      switch (o->tag) {
      case SOURCE_PORT:
         defer_driving_update(m, o->u.port.output);
         m->next_is_delta = true;
         break;
      case SOURCE_ACTIVE:
         wakeup_one(m, o->u.wakeable);
         break;
      default:
         should_not_reach_here();
      }
   }
}

static void set_switch(rt_model_t *m, rt_nexus_t *left, rt_nexus_t *right,
                       rt_proc_t *proc, unsigned control)
{
   // Change the state of a bidirectional switch, which is created the
   // first time

   if (left == right)
      return;

   if (m->switches == NULL)
      m->switches = hash_new(64);

   rt_switch_t *s = hash_get(m->switches, left);
   for (; s != NULL; s = next_switch(s, left)) {
      if (s->proc == proc && s->ends[0] == left && s->ends[1] == right)
         break;
   }

   const switch_state_t state = control & 3;

   if (s == NULL) {
      s = static_alloc(m, sizeof(rt_switch_t));
      s->proc      = proc;
      s->ends[0]   = left;
      s->ends[1]   = right;
      s->chain[0]  = hash_get(m->switches, left);
      s->chain[1]  = hash_get(m->switches, right);
      s->resistive = !!(control & 4);
      s->state     = SWITCH_OPEN;

      hash_put(m->switches, left, s);
      hash_put(m->switches, right, s);

      left->flags |= NET_F_SWITCH;
      right->flags |= NET_F_SWITCH;
   }

   if (s->state == state)
      return;

   s->state = state;

   update_switch_end(m, left);

   if (state == SWITCH_OPEN)
      update_switch_end(m, right);   // No longer connected
}

static void copy_to_driver(rt_model_t *m, rt_transfer_t *t)
{
   // Continuous assignment of a Verilog variable or net without a delay:
   // replace the strength of each bit

   const uint8_t *src = nexus_effective(t->source);
   const uint8_t strength = t->reject;
   const int count = t->count;

   if (t->after <= TRANSFER_INPUT && strength == 0) {
      put_driver(m, t->target, count, src, t->proc);   // Same strength
      return;
   }

   uint8_t small[128], *large LOCAL = NULL, *tmp = small;
   if (count > sizeof(small))
      tmp = large = xmalloc(count);

   int pos = 0;
   for (; pos + 8 <= count; pos += 8) {
      uint64_t bytes;
      memcpy(&bytes, src + pos, 8);
      bytes &= UINT64_C(0x0303030303030303);
      bytes |= strength * UINT64_C(0x0101010101010101);
      memcpy(tmp + pos, &bytes, 8);
   }

   for (; pos < count; pos++)
      tmp[pos] = (src[pos] & 3) | strength;

   put_driver(m, t->target, count, tmp, t->proc);
}

static void delay_port(rt_model_t *m, rt_transfer_t *t)
{
   // Copy a net to an input port with the delays from an SDF file.  The
   // pending change is cancelled if the net changes again before the end
   // of the delay.

   static const int8_t map[4][4] = {
      // To 0, 1, Z, X
      { -1,  0,  2,  6 },   // From 0
      {  1, -1,  4,  8 },   // From 1
      {  5,  3, -1, 11 },   // From Z
      {  9,  7, 10, -1 },   // From X
   };

   const uint8_t *src = nexus_effective(t->source);

   rt_nexus_t *n = t->target;
   for (int i = 0; i < t->count; i++, n = n->chain) {
      assert(n->width == 1);

      rt_port_delay_t *d = &(t->delays[i]);

      const uint8_t value =
         t->reject == 0 ? src[i] : (src[i] & 3) | (uint8_t)t->reject;

      if (value == d->last)
         continue;

      int64_t after;
      const int nth = map[d->last & 3][value & 3];
      if (nth >= 0) {
         after = d->values[nth];
         d->due = m->now + after;
      }
      else
         after = d->due - (int64_t)m->now;   // Only the strength is different

      d->last = value;

      if (after <= 0)
         put_driver(m, n, 1, &value, t->proc);
      else
         sched_driver(m, n, after, after, &value, t->proc);
   }
}

static void async_transfer_signal(rt_model_t *m, void *arg)
{
   rt_transfer_t *t = arg;

   assert(t->wakeable.pending);
   t->wakeable.pending = false;

   if (unlikely(t->delays != NULL)) {
      delay_port(m, t);
      return;
   }
   else if (t->after < 0) {
      copy_to_driver(m, t);
      return;
   }

   if (unlikely(jit_debug_hooks > 0))
      debug_process(m, t->proc);

   rt_nexus_t *n = t->target;
   char *vptr = nexus_effective(t->source);
   for (int count = t->count; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      sched_driver(m, n, t->after, t->reject, vptr, t->proc);
      vptr += n->width * n->size;
   }
}

static void async_run_trigger(rt_model_t *m, void *arg)
{
   rt_trigger_t *t = arg;

   assert(t->wakeable.pending);
   t->wakeable.pending = false;

   if (t->level_only || run_trigger(m, t)) {
      t->count++;
      wakeup_all(m, &(t->pending));
   }
}

static void iteration_limit_proc_cb(void *fn, void *arg, void *extra)
{
   diag_t *d = extra;
   rt_proc_t *proc = NULL;

   if (fn == async_run_process)
      proc = arg;
   else if (fn == async_transfer_signal) {
      rt_transfer_t *t = arg;
      proc = t->proc;
   }

   if (proc == NULL)
      return;

   const loc_t *loc = tree_loc(proc->where);
   diag_hint(d, loc, "process %s is active", istr(proc->name));
}

static void iteration_limit_driver_cb(void *fn, void *arg, void *extra)
{
   diag_t *d = extra;
   tree_t decl = NULL;

   if (fn == async_update_driver || fn == async_fast_driver) {
      rt_source_t *src = arg;
      if (src->tag == SOURCE_DRIVER)
         decl = src->u.driver.nexus->signal->where;
   }
   else if (fn == async_fast_all_drivers) {
      rt_signal_t *s = arg;
      decl = s->where;
   }

   if (decl == NULL)
      return;

   diag_hint(d, tree_loc(decl), "driver for %s %s is active",
             tree_kind(decl) == T_PORT_DECL ? "port" : "signal",
             istr(tree_ident(decl)));
}

static void reached_iteration_limit(rt_model_t *m)
{
   diag_t *d = diag_new(DIAG_FATAL, NULL);

   diag_printf(d, "limit of %d delta cycles reached", m->stop_delta);

   deferq_scan(&m->procq, iteration_limit_proc_cb, d);
   deferq_scan(&m->driverq, iteration_limit_driver_cb, d);

   diag_hint(d, NULL, "you can increase this limit with $bold$--stop-delta$$");
   diag_emit(d);

   m->force_stop = true;
}

static void resume_object_waiters(rt_model_t *m)
{
   // Objects of a class are not signals so a process that waits for a
   // change evaluates the expression again after others have run

   if (m->objects == NULL || m->objects->waiters == NULL)
      return;

   const bool changed = m->nruns != m->nwaits;
   m->nruns = m->nwaits = 0;

   if (!changed)
      return;

   while (m->objects->waiters != NULL)
      resume_waiter(m, m->objects, m->objects->waiters);
}

static void sync_event_cache(rt_model_t *m)
{
   for (int i = 0; i < m->eventsigs.count; i++) {
      rt_signal_t *s = m->eventsigs.items[i];
      assert(s->shared.flags & SIG_F_CACHE_EVENT);

      const bool event = s->nexus.last_event == m->now
         && s->nexus.event_delta == m->iteration;

      TRACE("sync event flag %d for %s", event, istr(tree_ident(s->where)));

      if (event)
         assert(s->shared.flags & SIG_F_EVENT_FLAG);   // Set by notify_event
      else
         s->shared.flags &= ~SIG_F_EVENT_FLAG;
   }
}

static void run_reactive(rt_model_t *m)
{
   // Run the reports of the assertions and the procedures of programs

   TRACE("begin observed region");

   deferq_run(m, &m->observedq);

   TRACE("begin reactive region");

   int count = 0;
   do {
      if (m->reactiveq.count == 0)
         deferq_swap(&m->reactiveq, &m->reinactiveq);

      if (m->reactiveq.count > 0) {
         deferq_swap(&m->next_reactiveq, &m->reactiveq);
         deferq_run(m, &m->next_reactiveq);
      }
      else {
         clear_skipped(m);
         deferq_run(m, &m->nonblockq);
      }

      if (m->reactiveq.count == 0)
         resume_object_waiters(m);

      if (m->stop_delta > 0 && ++count == m->stop_delta) {
         reached_iteration_limit(m);
         break;
      }
   } while ((m->reactiveq.count > 0 || m->reinactiveq.count > 0
             || m->nonblockq.count > 0) && !m->force_stop);

   clear_skipped(m);

   if (heap_size(m->driving_heap) > 0 || heap_size(m->effective_heap) > 0
       || m->procq.count > 0 || m->observedq.count > 0)
      m->next_is_delta = true;
}

static void model_cycle(rt_model_t *m)
{
   // Simulation cycle is described in LRM 93 section 12.6.4

   const bool is_delta_cycle = m->next_is_delta;
   m->next_is_delta = false;

   if (is_delta_cycle)
      m->iteration = m->iteration + 1;
   else {
      m->now = heap_min_key(m->eventq_heap);
      m->iteration = 0;
   }

   m->blocking_update = false;

   TRACE("begin cycle");

#if TRACE_DELTAQ > 0
   if (__trace_on)
      deltaq_dump(m);
#endif

   if (m->iteration == 0)
      run_callbacks(m, NEXT_TIME_STEP);

   run_callbacks(m, NEXT_CYCLE);

   if (!is_delta_cycle) {
      for (;;) {
         void *e = heap_extract_min(m->eventq_heap);
         switch (pointer_tag(e)) {
         case EVENT_PROCESS:
            {
               rt_proc_t *proc = untag_pointer(e, rt_proc_t);
               assert(proc->wakeable.delayed);
               proc->wakeable.delayed = false;
               procq_do(m, &proc->wakeable, async_run_process, proc);
            }
            break;
         case EVENT_DRIVER:
            {
               rt_source_t *source = untag_pointer(e, rt_source_t);
               deferq_do(&m->driverq, async_update_driver, source);
            }
            break;
         case EVENT_TIMEOUT:
            {
               rt_callback_t *cb = untag_pointer(e, rt_callback_t);
               deferq_do(&m->driverq, async_timeout_callback, cb);
            }
            break;
         case EVENT_PSEUDO:
            {
               // A non-blocking assignment with a delay updates the
               // variable after the processes that run at this time
               rt_source_t *source = untag_pointer(e, rt_source_t);
               source->u.pseudo.nexus->flags |= NET_F_NONBLOCK;
               deferq_do(&m->nonblockq, async_pseudo_source, source);
            }
            break;
         case EVENT_STIMULUS:
            {
               rt_stimulus_t *st = untag_pointer(e, rt_stimulus_t);
               deferq_do(&m->driverq, async_stimulus, st);
            }
            break;
         }

         if (heap_size(m->eventq_heap) == 0)
            break;
         else if (heap_min_key(m->eventq_heap) > m->now)
            break;
      }
   }

   deferq_swap(&m->next_driverq, &m->driverq);
   deferq_run(m, &m->next_driverq);

   do {
      for (int i = 0; i < m->reschedq.count; i++)
         (*m->reschedq.tasks[i].fn)(m, m->reschedq.tasks[i].arg);
      m->reschedq.count = 0;

      while (heap_size(m->driving_heap) > 0) {
         rt_nexus_t *n = heap_extract_min(m->driving_heap);
         update_driving(m, n, true);
      }

      while (heap_size(m->effective_heap) > 0) {
         rt_nexus_t *n = heap_extract_min(m->effective_heap);
         update_effective(m, n);
      }
   } while (m->reschedq.count > 0);

   sync_event_cache(m);

   m->blocking_update = true;

   assert(model_thread(m)->tlab->alloc == 0);

#if TRACE_SIGNALS > 0
   if (__trace_on)
      dump_signals(m, m->root);
#endif

   m->trigger_epoch++;
   deferq_run(m, &m->triggerq);  // Sensitivity list filter

   run_callbacks(m, START_OF_PROCESSES);

   if (m->shuffle)
      deferq_shuffle(&m->procq);

   // Run all non-postponed processes and event callbacks
   deferq_swap(&m->next_procq, &m->procq);
   deferq_run(m, &m->next_procq);

   // Verilog nets given a value during initialisation change from Z
   // at time zero once the initial and always procedures have started
   deferq_run(m, &m->zeroq);

   // An always_comb procedure runs once at time zero after the initial
   // and always procedures, see 1800-2023 section 9.2.2.2.1
   deferq_run(m, &m->combq);

   run_callbacks(m, END_OF_PROCESSES);

   if (unlikely(m->objects != NULL))
      resume_object_waiters(m);

   // Verilog scheduling regions

   if (m->next_is_delta)
      goto next_delta;

   if (m->inactiveq.count > 0) {
      TRACE("begin inactive region");
      deferq_swap(&m->next_inactiveq, &m->inactiveq);
      deferq_run(m, &m->next_inactiveq);

      if (unlikely(m->objects != NULL))
         resume_object_waiters(m);
   }

   if (m->next_is_delta)
      goto next_delta;

   clear_skipped(m);

   if (m->nonblockq.count > 0) {
      TRACE("begin non-blocking assignment region");
      deferq_run(m, &m->nonblockq);

      // Updates deferred because the nexus has several sources must not
      // wait for the next time step
      if (heap_size(m->driving_heap) > 0 || heap_size(m->effective_heap) > 0)
         m->next_is_delta = true;
   }

   if (m->next_is_delta)
      goto next_delta;

   if (m->observedq.count > 0 || m->reactiveq.count > 0)
      run_reactive(m);

 next_delta:
   if (!m->next_is_delta)
      run_callbacks(m, LAST_KNOWN_DELTA_CYCLE);

   if (!m->next_is_delta) {
      m->can_create_delta = false;

      // Run all postponed processes and event callbacks
      deferq_run(m, &m->postponedq);

      run_callbacks(m, END_TIME_STEP);

      m->can_create_delta = true;
   }
   else if (m->stop_delta > 0 && m->iteration == m->stop_delta)
      reached_iteration_limit(m);
}

static bool run_cycle_callback(rt_model_t *m)
{
   // Called between two simulation cycles so may force signals which
   // creates a new delta cycle

   const bool was_delta = m->next_is_delta;
   const bool result = (*m->cycle_fn)(m, m->cycle_user);

   if (!was_delta && m->next_is_delta && m->stop_delta > 0
       && m->iteration == m->stop_delta)
      reached_iteration_limit(m);

   return result;
}

static bool should_stop_now(rt_model_t *m, uint64_t stop_time)
{
   if (m->force_stop) {
      // Make sure we print the interrupted message if this was the
      // result of an interrupt
      jit_check_interrupt(m->jit);
      return true;
   }
   else if (m->next_is_delta)
      return false;
   else if (heap_size(m->eventq_heap) == 0)
      return true;
   else
      return heap_min_key(m->eventq_heap) > stop_time;
}

static bool stimuli_idle(rt_model_t *m)
{
   // True if the only events left are the edges of repeating stimuli and
   // no process was woken in a whole period of each of them: nothing can
   // change from now on except the stimuli themselves

   if (m->n_stimuli == 0 || m->next_is_delta
       || heap_size(m->eventq_heap) != m->n_stimuli)
      return false;

   for (rt_stimulus_t *it = m->stimuli; it; it = it->chain) {
      if (!it->queued)
         continue;
      else if (it->period == 0 || it->cancel != 0)
         return false;   // Will end by itself
      else if (m->now < m->stimulus_active + it->period)
         return false;
   }

   return true;
}

static void check_liveness_properties(rt_model_t *m, rt_scope_t *s)
{
   model_thread_t *thread = model_thread(m);

   for (int i = 0; i < s->properties.count; i++) {
      rt_prop_t *p = s->properties.items[i];
      if (p->strong) {
         TRACE("property %s in strong state", istr(p->name));

         // Passing an invalid state triggers the assertion failure
         jit_scalar_t args[] = {
            { .pointer = *mptr_get(p->privdata) ?: (void *)-1 },
            { .pointer = *mptr_get(p->scope->privdata) },
            { .integer = INT_MAX },
         };
         jit_vfastcall(m->jit, p->handle, args, ARRAY_LEN(args),
                       NULL, 0, thread->tlab);
      }
   }

   for (int i = 0; i < s->children.count; i++)
      check_liveness_properties(m, s->children.items[i]);
}

static void run_final_procs(rt_model_t *m, rt_scope_t *s)
{
   // A call to $finish stops the other final procedures

   for (int i = 0; i < s->procs.count && !m->force_stop; i++) {
      rt_proc_t *p = s->procs.items[i];
      if (is_final_proc(p))
         run_process(m, p);
   }

   for (int i = 0; i < s->children.count && !m->force_stop; i++)
      run_final_procs(m, s->children.items[i]);
}

void model_finish(rt_model_t *m)
{
   // Run the final procedures once at the end of the simulation, see
   // 1800-2023 section 9.2.3

   if (m->finished || m->root == NULL || model_thread(m)->tlab == NULL)
      return;   // Was not initialised

   MODEL_ENTRY(m);

   m->finished = true;

   const bool force_stop = m->force_stop;
   m->force_stop = false;
   run_final_procs(m, m->root);
   m->force_stop |= force_stop;

   report_covers(m);
}

void model_run(rt_model_t *m, uint64_t stop_time)
{
   MODEL_ENTRY(m);

   if (m->finish_reset)
      model_finish(m);

   if (m->force_stop)
      return;   // Was error during intialisation

   run_callbacks(m, START_OF_SIMULATION);

   if (m->next_is_delta)
      m->stimulus_active = m->now;
   else if (stop_time >= TIME_HIGH && stimuli_idle(m))
      stop_time = m->now;   // Only stimuli would run

   m->run_limit = stop_time;
   m->interrupted = false;

   while (!should_stop_now(m, m->run_limit)) {
      if (!m->next_is_delta && atomic_xchg(&m->break_request, false)) {
         m->interrupted = true;   // Between two time steps
         break;
      }

      model_cycle(m);

      if (m->cycle_fn != NULL && !run_cycle_callback(m)) {
         m->interrupted = true;
         break;
      }
   }

   atomic_store(&m->break_request, false);

   stop_time = m->interrupted ? m->now : m->run_limit;

   // Every event up to the stop time has now been processed even if
   // nothing happened at that time
   if (!m->force_stop && stop_time < TIME_HIGH)
      m->stop_time = MAX(m->stop_time, stop_time);

   if (m->force_stop)
      model_finish(m);   // Called $finish

   run_callbacks(m, END_OF_SIMULATION);

   if (m->liveness)
      check_liveness_properties(m, m->root);
}

bool model_step(rt_model_t *m)
{
   MODEL_ENTRY(m);

   if (!m->force_stop)
      model_cycle(m);

   return should_stop_now(m, TIME_HIGH);
}

bool model_step_cycle(rt_model_t *m, bool finish_time_step)
{
   // Like model_run but stops after one simulation cycle, or after the
   // last delta cycle of the current time step if requested

   MODEL_ENTRY(m);

   if (m->force_stop)
      return false;   // Was error during intialisation

   run_callbacks(m, START_OF_SIMULATION);

   if (m->next_is_delta)
      m->stimulus_active = m->now;

   do {
      if (should_stop_now(m, TIME_HIGH))
         break;

      model_cycle(m);

      if (m->cycle_fn != NULL && !run_cycle_callback(m))
         break;
   } while (finish_time_step && m->next_is_delta);

   run_callbacks(m, END_OF_SIMULATION);

   return !should_stop_now(m, TIME_HIGH);
}

static inline void check_postponed(int64_t after, rt_proc_t *proc)
{
   if (unlikely(proc->wakeable.postponed && after == 0))
      fatal("postponed process %s cannot cause a delta cycle",
            istr(proc->name));
}

static inline void check_reject_limit(rt_signal_t *s, uint64_t after,
                                      uint64_t reject)
{
   if (unlikely(reject > after))
      jit_msg(NULL, DIAG_FATAL, "signal %s pulse reject limit %s is greater "
              "than delay %s", istr(tree_ident(s->where)),
              trace_time(reject), trace_time(after));
}

static inline void check_delay(int64_t delay)
{
   if (unlikely(delay < 0)) {
      char buf[32];
      fmt_time_r(buf, sizeof(buf), delay, " ");
      jit_msg(NULL, DIAG_FATAL, "illegal negative delay %s", buf);
   }
}

void sched_force(rt_model_t *m, rt_signal_t *s, const void *values,
                 int offset, size_t count)
{
   RT_LOCK(s->lock);

   TRACE("schedule force signal %s+%d to %s", istr(tree_ident(s->where)),
         offset, fmt_values(values, count));

   assert(m->can_create_delta);

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   const char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      set_slow_flag(n, NET_F_FORCED);

      rt_source_t *src = get_pseudo_source(m, n, SOURCE_FORCING);
      copy_value_ptr(n, &(src->u.pseudo.waveforms.value), vptr);
      src->u.pseudo.waveforms.when = m->now;
      src->site = 0;
      src->disconnected = 0;

      waveform_t *w = alloc_waveform(m);
      w->when  = m->now;
      w->next  = NULL;
      w->value = alloc_value(m, n);

      copy_value_ptr(n, &w->value, vptr);

      queue_waveform(m, &src->u.pseudo.waveforms, w);

      deltaq_insert_pseudo_source(m, 0, src);

      vptr += n->width * n->size;
   }
}

void sched_release(rt_model_t *m, rt_signal_t *s, int offset, size_t count)
{
   RT_LOCK(s->lock);

   TRACE("schedule release signal %s+%d", istr(tree_ident(s->where)), offset);

   assert(m->can_create_delta);

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      n->flags &= ~NET_F_FORCED;

      rt_source_t *src = get_pseudo_source(m, n, SOURCE_FORCING);
      deltaq_insert_pseudo_source(m, 0, src);
   }
}

static void force_from_site(rt_model_t *m, rt_signal_t *s, const void *values,
                            int offset, size_t count, void *context, int site)
{
   RT_LOCK(s->lock);

   TRACE("force signal %s+%d to %s", istr(tree_ident(s->where)), offset,
         fmt_values(values, count));

   // A procedural assign has no effect until the force is released
   const source_kind_t kind =
      (site < 0 ? -site : site) & FORCE_SITE_ASSIGN
      ? SOURCE_ASSIGN : SOURCE_FORCING;

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   const char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      if (site < 0 && !(n->flags & NET_F_FORCED)) {
         vptr += n->width * n->size;
         continue;
      }

      rt_source_t *src = get_pseudo_source(m, n, kind);
      if (site < 0) {
         // The expression changed after the statement was executed
         if (src->disconnected || src->site != -site
             || src->u.pseudo.context != context) {
            vptr += n->width * n->size;
            continue;
         }
      }
      else {
         src->site = site;
         src->u.pseudo.context = context;
      }

      set_slow_flag(n, NET_F_FORCED);

      copy_value_ptr(n, &(src->u.pseudo.waveforms.value), vptr);
      src->u.pseudo.waveforms.when = m->now;
      src->disconnected = 0;

      update_driving(m, n, true);
      if (n->flags & NET_F_EFFECTIVE)
         calculate_effective_value(m, n);

      vptr += n->width * n->size;
   }
}

void force_signal(rt_model_t *m, rt_signal_t *s, const void *values,
                  int offset, size_t count)
{
   force_from_site(m, s, values, offset, count, NULL, 0);
}

static bool has_continuous_driver(rt_nexus_t *n)
{
   // The continuous assignment to a Verilog variable gives its value
   // again after a release, see 1800-2023 section 10.6.2

   if (n->flags & NET_F_SWITCH)
      return true;
   else if (tree_kind(n->signal->where) != T_VERILOG)
      return false;

   for (rt_source_t *s = &(n->sources); s && n->n_sources > 0;
        s = s->chain_input) {
      if (s->tag == SOURCE_DRIVER || s->tag == SOURCE_PORT)
         return true;
   }

   return false;
}

void release_signal(rt_model_t *m, rt_signal_t *s, int offset, size_t count,
                    release_mode_t mode)
{
   RT_LOCK(s->lock);

   TRACE("release signal %s+%d", istr(tree_ident(s->where)), offset);

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      const source_kind_t kind =
         mode == RELEASE_DEASSIGN ? SOURCE_ASSIGN : SOURCE_FORCING;

      rt_source_t *src = get_pseudo_source(m, n, kind);
      src->disconnected = 1;

      update_forced_flag(n);

      const bool recompute =
         (n->flags & NET_F_FORCED) || has_continuous_driver(n);

      switch (recompute ? RELEASE_RECOMPUTE : mode) {
      case RELEASE_RECOMPUTE:
         update_driving(m, n, true);
         if (n->flags & NET_F_EFFECTIVE)
            calculate_effective_value(m, n);
         break;
      case RELEASE_RETAIN:
      case RELEASE_DEASSIGN:
         break;
      default:
         should_not_reach_here();
      }
   }
}

static bool heap_delete_ptr_cb(uint64_t key, void *value, void *ctx)
{
   return value == ctx;
}

static inline void record_effect(rt_model_t *m)
{
   // The running process changed something: see run_armed_process

   if (m->recorder != NULL) {
      m->recorder->quiet = false;
      m->recorder = NULL;
   }
}

static inline void record_update(rt_model_t *m, rt_nexus_t *n,
                                 update_kind_t kind)
{
   rt_idle_t *idle = m->recorder;
   if (idle == NULL)
      return;

   if (idle->count == idle->max) {
      idle->max = MAX(PENDING_MIN, idle->max * 2);
      idle->updates = xrealloc_array(idle->updates, idle->max, sizeof(void *));
   }

   idle->updates[idle->count++] = tag_pointer(n, kind);
}

static void save_change(rt_model_t *m, rt_nexus_t *n)
{
   // Called before the first change of a nexus by a combinational process

   const size_t valuesz = n->size * n->width;

   if (m->nchanges == m->maxchanges) {
      m->maxchanges = MAX(PENDING_MIN, m->maxchanges * 2);
      m->changes = xrealloc_array(m->changes, m->maxchanges, sizeof(change_t));
   }

   if (m->old_size + valuesz > m->old_max) {
      m->old_max = MAX(m->old_size + valuesz, m->old_max * 2);
      m->old_values = xrealloc(m->old_values, m->old_max);
   }

   change_t *c = &(m->changes[m->nchanges++]);
   c->nexus  = n;
   c->width  = n->width;
   c->offset = m->old_size;
   c->when   = n->last_event;

   memcpy(m->old_values + m->old_size, nexus_effective(n), valuesz);
   m->old_size += valuesz;

   n->last_event = EVENT_DEFERRED;
}

static void notify_changes(rt_model_t *m)
{
   // Two processes which first assign a default value and then another one
   // would wake each other forever if every assignment was an event, so
   // compare the values from before and after a combinational process

   m->defer_events = false;

   for (unsigned i = 0; i < m->nchanges; i++) {
      const change_t *c = &(m->changes[i]);
      const unsigned char *old = m->old_values + c->offset;

      rt_nexus_t *n = c->nexus;
      for (int count = c->width; count > 0; n = n->chain) {
         count -= n->width;
         assert(count >= 0);

         const size_t valuesz = n->size * n->width;

         if (n->last_event == EVENT_DEFERRED)
            n->last_event = c->when;

         if (!cmp_bytes(nexus_effective(n), old, valuesz)) {
            memcpy(nexus_last_value(n), old, valuesz);
            m->trigger_epoch++;

            n->last_event = m->now;
            n->event_delta = m->iteration;

            if (n->flags & NET_F_CACHE_EVENT)
               n->signal->shared.flags |= SIG_F_EVENT_FLAG;

            wakeup_all(m, &(n->pending));
         }

         old += valuesz;
      }
   }

   m->nchanges = 0;
   m->old_size = 0;
}

void deposit_signal(rt_model_t *m, rt_signal_t *s, const void *values,
                    int offset, size_t count)
{
   RT_LOCK(s->lock);

   TRACE("deposit signal %s+%d value=%s count=%zd", istr(tree_ident(s->where)),
         offset, fmt_values(values, count * s->nexus.size), count);

   assert(get_active_wakeable() == NULL || !get_active_wakeable()->postponed);

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   const char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      unsigned char *eff = nexus_effective(n);
      unsigned char *last = nexus_last_value(n);

      const size_t valuesz = n->size * n->width;

      if (n->flags & NET_F_FORCED) {
         record_effect(m);
         vptr += valuesz;
         continue;
      }

      record_update(m, n, UPDATE_BLOCKING);

      if (!cmp_bytes(eff, vptr, valuesz)) {
         record_effect(m);
         restore_skipped(m, n);

         if (m->defer_events) {
            if (n->last_event != EVENT_DEFERRED) {
               keep_samples(m, n);
               save_change(m, n);
            }

            memcpy(eff, vptr, valuesz);
         }
         else {
            keep_samples(m, n);
            copy2(last, eff, vptr, valuesz);
            m->trigger_epoch++;

            // Assigned by a function called from the initial value of a
            // variable
            if (m->iteration < 0 && (n->flags & NET_F_HAS_INITIAL))
               memcpy(nexus_initial(n), vptr, valuesz);

            n->last_event = m->now;
            n->event_delta = m->iteration;

            if (n->flags & NET_F_CACHE_EVENT)
               n->signal->shared.flags |= SIG_F_EVENT_FLAG;

            wakeup_all(m, &(n->pending));
         }
      }

      if (n->flags & NET_F_PENDING) {
         // Cancel any deferred effective value update
         record_effect(m);
         heap_delete(m->effective_heap, heap_delete_ptr_cb, n);
         n->flags &= ~NET_F_PENDING;
      }

      vptr += valuesz;
   }
}

void sched_deposit(rt_model_t *m, rt_signal_t *s, const void *values,
                   int offset, size_t count, int64_t after, bool nonblock)
{
   RT_LOCK(s->lock);

   TRACE("schedule deposit %s+%d value=%s count=%zd after=%s",
         istr(tree_ident(s->where)), offset,
         fmt_values(values, count * s->nexus.size), count, trace_time(after));

   assert(m->can_create_delta);

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   const char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      if (nonblock && after == 0) {
         if (can_skip_nonblocking(n, vptr)) {
            record_update(m, n, UPDATE_NONBLOCK);
            skip_nonblocking(m, n);
         }
         else {
            record_effect(m);
            queue_nonblocking(m, n, vptr);
         }

         vptr += n->width * n->size;
         continue;
      }

      record_effect(m);

      rt_source_t *src = get_pseudo_source(m, n, SOURCE_DEPOSIT);

      waveform_t *w = alloc_waveform(m);
      w->when  = m->now + after;
      w->next  = NULL;
      w->value = alloc_value(m, n);

      copy_value_ptr(n, &w->value, vptr);

      queue_waveform(m, &src->u.pseudo.waveforms, w);

      deltaq_insert_pseudo_source(m, after, src);

      vptr += n->width * n->size;
   }
}

static void advance_time(rt_model_t *m)
{
   // The last run may have ended at a time with no events: move there so
   // that a change made now does not happen at the time of the last event

   if (m->next_is_delta || m->stop_time <= m->now)
      return;
   else if (heap_size(m->eventq_heap) > 0
            && heap_min_key(m->eventq_heap) <= m->stop_time)
      return;

   m->now = m->stop_time;
   m->iteration = -1;   // Next cycle is the first one at this time
}

static int begin_update(rt_model_t *m)
{
   // Update signals between two simulation cycles as if in the update
   // phase of the next one, in which the events are then visible.  Before
   // the first cycle this only changes the initial values.

   advance_time(m);

   const int save = m->iteration;
   if (save >= 0 || m->now > 0)
      m->iteration++;

   m->blocking_update = false;
   return save;
}

static void end_update(rt_model_t *m, int save)
{
   // Continuous assignments run in the update phase of the next cycle
   for (int i = 0; i < m->reschedq.count; i++)
      deferq_do(&m->driverq, m->reschedq.tasks[i].fn, m->reschedq.tasks[i].arg);
   m->reschedq.count = 0;

   m->iteration = save;
   m->next_is_delta = true;
}

void model_force(rt_model_t *m, rt_signal_t *s, const void *values,
                 int offset, size_t count)
{
   MODEL_ENTRY(m);

   const int save = begin_update(m);
   force_signal(m, s, values, offset, count);
   end_update(m, save);
}

void model_release(rt_model_t *m, rt_signal_t *s, int offset, size_t count,
                   release_mode_t mode)
{
   MODEL_ENTRY(m);

   const int save = begin_update(m);
   release_signal(m, s, offset, count, mode);
   end_update(m, save);
}

void model_deposit(rt_model_t *m, rt_signal_t *s, const void *values,
                   int offset, size_t count)
{
   MODEL_ENTRY(m);

   advance_time(m);
   sched_deposit(m, s, values, offset, count, 0, false);
}

static uint64_t stimulus_time(uint64_t base, uint64_t delay)
{
   return delay < TIME_HIGH - base ? base + delay : TIME_HIGH;
}

static void queue_stimulus(rt_model_t *m, rt_stimulus_t *st)
{
   if (st->next == st->count && st->period > 0) {
      st->base = stimulus_time(st->base, st->period);
      st->next = 0;
   }

   uint64_t when = TIME_HIGH;
   if (st->next < st->count)
      when = stimulus_time(st->base, st->times[st->next]);

   if (st->cancel > 0)
      when = MIN(when, stimulus_time(st->start, st->cancel));

   if (when == TIME_HIGH)
      return;

   heap_insert(m->eventq_heap, when, tag_pointer(st, EVENT_STIMULUS));
   st->queued = true;
   m->n_stimuli++;
}

static void stimulus_activity_cb(rt_model_t *m, void *arg)
{
   // Called after the signals have been updated in a cycle where a
   // stimulus changed: find out if anything in the design reacted

   bool active = m->next_is_delta || m->procq.count > 0
      || m->reactiveq.count > 0
      || heap_size(m->eventq_heap) != m->n_stimuli;

   for (int i = 0; !active && i < m->postponedq.count; i++)
      active = m->postponedq.tasks[i].fn != async_watch_callback;

   if (active)
      m->stimulus_active = m->now;
   else if (m->run_limit >= TIME_HIGH && stimuli_idle(m))
      m->run_limit = m->now;
}

static void async_stimulus(rt_model_t *m, void *arg)
{
   rt_stimulus_t *st = arg;

   assert(st->queued);
   st->queued = false;
   m->n_stimuli--;

   rt_signal_t *s = st->signal;
   RT_LOCK(s->lock);

   const uint8_t *vptr = NULL;
   if (st->cancel > 0 && m->now >= st->start + st->cancel)
      st->released = true;
   else {
      vptr = st->values + (size_t)st->next * st->width * s->nexus.size;
      st->current = st->next++;
      queue_stimulus(m, st);
   }

   TRACE("stimulus %s signal %s+%d", vptr ? "force" : "release",
         istr(tree_ident(s->where)), st->offset);

   int count = st->width;
   rt_nexus_t *n = split_nexus(m, s, st->offset, count);
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      rt_source_t *src = get_pseudo_source(m, n, SOURCE_FORCING);

      if (vptr != NULL) {
         set_slow_flag(n, NET_F_FORCED);
         copy_value_ptr(n, &(src->u.pseudo.waveforms.value), vptr);
         src->u.pseudo.waveforms.when = m->now;
         src->site = 0;
         src->disconnected = 0;
         vptr += n->width * n->size;
      }
      else {
         src->disconnected = 1;
         update_forced_flag(n);
         if (st->mode == RELEASE_RETAIN && !(n->flags & NET_F_FORCED))
            continue;
      }

      update_driving(m, n, false);
   }

   model_set_phase_cb(m, START_OF_PROCESSES, stimulus_activity_cb, NULL);
}

void model_start_stimulus(rt_model_t *m, rt_stimulus_t *st)
{
   assert(st->count > 0);
   assert(!st->queued);

   if (st->times[0] == 0)
      model_force(m, st->signal, st->values, st->offset, st->width);

   MODEL_ENTRY(m);

   st->start = st->base = model_stop_time(m);
   st->next = st->times[0] == 0 ? 1 : 0;
   st->current = (int)st->next - 1;
   st->released = false;

   st->chain = m->stimuli;
   m->stimuli = st;

   m->stimulus_active = st->start;

   {
      // Split now as this must not happen while updating drivers
      RT_LOCK(st->signal->lock);
      split_nexus(m, st->signal, st->offset, st->width);
   }

   queue_stimulus(m, st);
}

static bool heap_delete_stimulus_cb(uint64_t key, void *value, void *search)
{
   return pointer_tag(value) == EVENT_STIMULUS
      && untag_pointer(value, rt_stimulus_t) == search;
}

void model_stop_stimulus(rt_model_t *m, rt_stimulus_t *st)
{
   // The signal keeps the value it has

   if (st->queued) {
      heap_delete(m->eventq_heap, heap_delete_stimulus_cb, st);
      st->queued = false;
      m->n_stimuli--;
   }

   for (rt_stimulus_t **p = &(m->stimuli); *p; p = &((*p)->chain)) {
      if (*p == st) {
         *p = st->chain;
         return;
      }
   }

   should_not_reach_here();
}

bool model_can_create_delta(rt_model_t *m)
{
   return m->can_create_delta;
}

bool model_time_step_open(rt_model_t *m)
{
   // True if signals can still change at the present time: a process is
   // suspended in the middle of a cycle or another delta cycle follows
   return m->next_is_delta || model_thread(m)->active_obj != NULL;
}

int64_t model_now(rt_model_t *m, unsigned *deltas)
{
   if (deltas != NULL)
      *deltas = MAX(m->iteration, 0);

   return m->now;
}

int64_t model_stop_time(rt_model_t *m)
{
   // Simulation has been completed up to this time, which is later than
   // the current time if a run ended at a time with no events
   return MAX(m->now, m->stop_time);
}

int64_t model_next_time(rt_model_t *m)
{
   if (heap_size(m->eventq_heap) == 0)
      return TIME_HIGH;
   else
      return heap_min_key(m->eventq_heap);
}

bool model_finished(rt_model_t *m)
{
   // True if a run without a time limit has nothing left to do
   return heap_size(m->eventq_heap) == 0 || stimuli_idle(m);
}

void model_stop(rt_model_t *m)
{
   relaxed_store(&m->force_stop, true);
}

bool model_finish_reset(rt_model_t *m)
{
   // Called by $finish: an initialiser cannot be abandoned as the final
   // procedures may use the variables of any instance

   if (m == NULL || m->finish_reset || model_thread(m)->tlab != NULL)
      return false;

   return (m->finish_reset = true);
}

void model_set_run_limit(rt_model_t *m, uint64_t stop_time)
{
   // Moves the end of the run in progress, for example when a breakpoint
   // is set while a process is suspended in the middle of the run
   m->run_limit = stop_time;
}

void model_break(rt_model_t *m)
{
   // Ends the run in progress before the next time step, for example on
   // Ctrl-C in the shell: safe to call from a signal handler
   atomic_store(&m->break_request, true);
}

bool model_interrupted(rt_model_t *m)
{
   // True if the last call to model_run returned because of model_break
   return m->interrupted;
}

bool model_pause(rt_model_t *m)
{
   // Returns false if no callback suspends the running process in which
   // case the caller should end the simulation
   if (m->pause_fn == NULL)
      return false;

   return (*m->pause_fn)(m, m->pause_user);
}

void model_set_pause_cb(rt_model_t *m, rt_pause_fn_t fn, void *user)
{
   m->pause_fn   = fn;
   m->pause_user = user;
}

void model_set_cycle_cb(rt_model_t *m, rt_cycle_fn_t fn, void *user)
{
   // Function called after each simulation cycle when it cannot change
   // the result of the cycle, returns false to end the run
   m->cycle_fn   = fn;
   m->cycle_user = user;
}

bool model_signal_event(rt_model_t *m, rt_signal_t *s, int offset,
                        size_t count)
{
   // True if part of the signal had an event in the last cycle

   rt_nexus_t *n = &(s->nexus);
   for (int first = 0; n != NULL && first < offset + count; n = n->chain) {
      if (first + n->width > offset && n->last_event == m->now
          && n->event_delta == m->iteration)
         return true;

      first += n->width;
   }

   return false;
}

void model_set_phase_cb(rt_model_t *m, model_phase_t phase, rt_event_fn_t fn,
                        void *user)
{
   // Add to end of list so callbacks are called in registration order
   rt_callback_t **p = &(m->phase_cbs[phase]);
   for (; *p; p = &(*p)->next);

   rt_callback_t *cb = xcalloc(sizeof(rt_callback_t));
   cb->next = NULL;
   cb->fn   = fn;
   cb->user = user;

   *p = cb;
}

void model_set_timeout_cb(rt_model_t *m, uint64_t when, rt_event_fn_t fn,
                          void *user)
{
   rt_callback_t *cb = xcalloc(sizeof(rt_callback_t));
   cb->next = NULL;
   cb->fn   = fn;
   cb->user = user;

   assert(when > m->now);   // TODO: delta timeouts?

   void *e = tag_pointer(cb, EVENT_TIMEOUT);
   heap_insert(m->eventq_heap, when, e);
}

rt_watch_t *watch_new(rt_model_t *m, sig_event_fn_t fn, void *user,
                      watch_kind_t kind, unsigned slots)
{
   rt_watch_t *w = xcalloc_flex(sizeof(rt_watch_t), slots,
                                sizeof(rt_signal_t *));
   w->fn        = fn;
   w->chain_all = m->watches;
   w->user_data = user;
   w->num_slots = slots;

   w->wakeable.kind      = W_WATCH;
   w->wakeable.postponed = (kind == WATCH_POSTPONED);
   w->wakeable.pending   = false;
   w->wakeable.delayed   = false;

   w->chain_prev = &m->watches;
   if (m->watches != NULL)
      m->watches->chain_prev = &(w->chain_all);

   m->watches = w;

   return w;
}

void watch_free(rt_model_t *m, rt_watch_t *w)
{
   assert(!w->wakeable.zombie);

   for (int i = 0; i < w->next_slot; i++) {
      rt_nexus_t *n = &(w->signals[i]->nexus);
      for (int j = 0; j < w->signals[i]->n_nexus; j++, n = n->chain)
         clear_event(m, &(n->pending), &(w->wakeable));
   }

   assert(*w->chain_prev == w);

   if (w->chain_all != NULL)
      w->chain_all->chain_prev = w->chain_prev;
   *w->chain_prev = w->chain_all;

   if (w->wakeable.pending)
      w->wakeable.zombie = true;   // Will be freed in callback
   else
      free(w);
}

void model_set_event_cb(rt_model_t *m, rt_signal_t *s, int offset,
                        int count, rt_watch_t *w)
{
   assert(!w->wakeable.zombie);
   assert(w->next_slot < w->num_slots);
   assert(offset >= 0);
   assert(count >= 0);
   assert(offset + count <= signal_width(s));

   w->signals[w->next_slot++] = s;

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      sched_event(m, &(n->pending), &(w->wakeable));
   }
}

static void handle_interrupt_cb(jit_t *j, void *ctx)
{
   rt_proc_t *proc = get_active_proc();

   if (proc != NULL)
      jit_msg(NULL, DIAG_FATAL, "interrupted in process %s", istr(proc->name));
   else {
      diag_t *d = diag_new(DIAG_FATAL, NULL);
      diag_printf(d, "interrupted");
      diag_emit(d);
   }
}

void model_interrupt(rt_model_t *m)
{
   relaxed_store(&m->finished, true);   // Skip the final procedures
   model_stop(m);
   jit_interrupt(m->jit, handle_interrupt_cb, m);
}

int model_stop_status(rt_model_t *m)
{
   // Not zero if a failure ended the simulation
   int status;
   if (jit_exit_status(m->jit, &status))
      return status;
   else if (m->stop_delta > 0 && m->iteration == m->stop_delta)
      return EXIT_FAILURE;
   else
      return EXIT_SUCCESS;
}

int model_exit_status(rt_model_t *m)
{
   int status;
   if (jit_exit_status(m->jit, &status))
      return status;
   else if (m->stop_delta > 0 && m->iteration == m->stop_delta)
      return EXIT_FAILURE;
   else
      return get_vhdl_assert_exit_status();
}

static bool nexus_active(rt_model_t *m, rt_nexus_t *nexus)
{
   if (nexus->n_sources > 0) {
      for (rt_source_t *s = &(nexus->sources); s; s = s->chain_input) {
         if (s->tag == SOURCE_PORT) {
            RT_LOCK(s->u.port.input->signal->lock);
            if (nexus_active(m, s->u.port.input))
               return true;
         }
         else if (is_pseudo_source(s->tag)) {
            // The signal was forced or released in this cycle
            if (s->u.pseudo.waveforms.when == m->now
                && nexus->active_delta == m->iteration)
               return true;
         }
         else if (s->tag == SOURCE_DRIVER
                  && transaction_time(&(s->u.driver.waveforms)) == m->now) {
            if (nexus->active_delta == m->iteration)
               return true;
            else if (nexus->active_delta == m->iteration + 1 && s->was_active)
               return true;
         }
      }
   }

   return false;
}

static uint64_t nexus_last_active(rt_model_t *m, rt_nexus_t *nexus)
{
   int64_t last = TIME_HIGH;

   if (nexus->n_sources > 0) {
      for (rt_source_t *s = &(nexus->sources); s; s = s->chain_input) {
          if (s->tag == SOURCE_PORT) {
             RT_LOCK(s->u.port.input->signal->lock);
             last = MIN(last, nexus_last_active(m, s->u.port.input));
         }
         else {
            const waveform_t *w = is_pseudo_source(s->tag)
               ? &(s->u.pseudo.waveforms) : &(s->u.driver.waveforms);
            const uint64_t when = transaction_time(w);
            if (when <= m->now)
               last = MIN(last, m->now - when);
         }
      }
   }

   return last;
}

void get_forcing_value(rt_signal_t *s, uint8_t *value)
{
   uint8_t *p = value;
   rt_nexus_t *n = &(s->nexus);
   for (int i = 0; i < s->n_nexus; i++, n = n->chain) {
      if (!(n->flags & NET_F_FORCED)) {
         // Only part of the signal is forced
         memcpy(p, nexus_effective(n), n->width * n->size);
         p += n->width * n->size;
         continue;
      }

      assert(n->n_sources > 0);
      rt_source_t *s = NULL;
      for (rt_source_t *it = &(n->sources); it; it = it->chain_input) {
         if (it->tag == SOURCE_FORCING && (!it->disconnected || s == NULL))
            s = it;
         else if (it->tag == SOURCE_ASSIGN && !it->disconnected
                  && (s == NULL || s->disconnected))
            s = it;
      }
      assert(s != NULL);

      memcpy(p, value_ptr(n, &(s->u.pseudo.waveforms.value)),
             n->width * n->size);
      p += n->width * n->size;
   }
   assert(p == value + s->shared.size);
}

static void arm_trigger(rt_model_t *m, rt_trigger_t *t, rt_wakeable_t *obj)
{
   switch (t->kind) {
   case CMP_TRIGGER:
      {
         assert(t->nargs == 3);
         rt_signal_t *s = t->args[0].pointer;
         int32_t offset = t->args[1].integer;

         rt_nexus_t *n = split_nexus(m, s, offset, 1);
         sched_event(m, &(n->pending), obj);
      }
      break;
   case FUNC_TRIGGER:
      {
         if (t->nargs >= 3) {
            sig_shared_t *ss = t->args[1].pointer;
            int32_t offset = t->args[2].integer;

            rt_signal_t *s = container_of(ss, rt_signal_t, shared);

            rt_nexus_t *n = split_nexus(m, s, offset, 1);
            sched_event(m, &(n->pending), obj);
         }
      }
      break;
   case LEVEL_TRIGGER:
      {
         assert(t->nargs == 3);
         rt_signal_t *s = t->args[0].pointer;
         int32_t offset = t->args[1].integer;
         int32_t count = t->args[2].integer;

         rt_nexus_t *n = split_nexus(m, s, offset, count);
         for (; count > 0; n = n->chain) {
            sched_event(m, &(n->pending), obj);

            count -= n->width;
            assert(count >= 0);
         }
      }
      break;
   case OR_TRIGGER:
      {
         assert(t->nargs == 2);
         arm_trigger(m, t->args[0].pointer, obj);
         arm_trigger(m, t->args[1].pointer, obj);
      }
      break;
   }
}

static void disarm_trigger(rt_model_t *m, rt_trigger_t *t, rt_wakeable_t *obj)
{
   assert(t->level_only);

   if (t->kind == OR_TRIGGER) {
      disarm_trigger(m, t->args[0].pointer, obj);
      disarm_trigger(m, t->args[1].pointer, obj);
   }
   else {
      rt_signal_t *s = t->args[0].pointer;
      int32_t offset = t->args[1].integer;
      int32_t count = t->args[2].integer;

      rt_nexus_t *n = split_nexus(m, s, offset, count);
      for (; count > 0; n = n->chain) {
         clear_event(m, &(n->pending), obj);

         count -= n->width;
         assert(count >= 0);
      }
   }
}

static void replace_operand(rt_model_t *m, rt_trigger_t *t)
{
   // The event control of an always_comb or always @* procedure with many
   // signals creates a trigger for each signal and one or trigger for each
   // step in the chain, but only the last one has a waiting process.  The
   // new trigger takes the place of its operands in the pending lists so
   // the order in which processes wake up does not change.  An edge is
   // not removed as its cached result is used by the or trigger.

   if (t->level_only && t->armed && !t->keep) {
      disarm_trigger(m, t, &(t->wakeable));
      t->armed = false;
   }
}

static void keep_trigger(rt_model_t *m, rt_trigger_t *t)
{
   t->keep = true;

   if (!t->armed) {
      arm_trigger(m, t, &(t->wakeable));
      t->armed = true;
   }
}

static void grow_trigger_table(rt_model_t *m)
{
   const unsigned newsz = MAX(m->triggertabsz * 2, TRIGGER_TAB_MIN);
   rt_trigger_t **newtab = xcalloc_array(newsz, sizeof(rt_trigger_t *));

   for (int i = 0; i < m->triggertabsz; i++) {
      for (rt_trigger_t *t = m->triggertab[i], *next; t; t = next) {
         next = t->chain;

         rt_trigger_t **bucket = &(newtab[t->hash % newsz]);
         t->chain = *bucket;
         *bucket = t;
      }
   }

   free(m->triggertab);
   m->triggertab = newtab;
   m->triggertabsz = newsz;
}

static rt_trigger_t *new_trigger(rt_model_t *m, trigger_kind_t kind,
                                 uint64_t hash, jit_handle_t handle,
                                 unsigned nargs, const jit_scalar_t *args)
{
   if (m->ntriggers >= m->triggertabsz)
      grow_trigger_table(m);

   rt_trigger_t **bucket = &(m->triggertab[hash % m->triggertabsz]);

   for (rt_trigger_t *exist = *bucket; exist; exist = exist->chain) {
      bool hit = exist->hash == hash
         && exist->handle == handle
         && exist->nargs == nargs
         && exist->kind == kind;

      for (int i = 0; hit && i < nargs; i++)
         hit &= (exist->args[i].integer == args[i].integer);

      if (hit) {
         exist->keep = true;   // May be used by another process
         return exist;
      }
   }

   const size_t argsz = nargs * sizeof(jit_scalar_t);

   rt_trigger_t *t = static_alloc(m, sizeof(rt_trigger_t) + argsz);
   memset(t, '\0', sizeof(rt_trigger_t));
   t->wakeable.kind = W_TRIGGER;
   t->handle = handle;
   t->nargs  = nargs;
   t->epoch  = UINT64_MAX;
   t->hash   = hash;
   t->kind   = kind;
   t->chain  = *bucket;
   memcpy(t->args, args, argsz);

   // These are only woken by an event so the result is always true
   switch (kind) {
   case LEVEL_TRIGGER:
      t->level_only = true;
      break;
   case OR_TRIGGER:
      {
         rt_trigger_t *left = args[0].pointer;
         rt_trigger_t *right = args[1].pointer;
         t->level_only = left->level_only && right->level_only;

         replace_operand(m, left);
         replace_operand(m, right);
      }
      break;
   default:
      break;
   }

   arm_trigger(m, t, &(t->wakeable));
   t->armed = true;

   m->ntriggers++;
   return (*bucket = t);
}

void call_with_model(rt_model_t *m, void (*cb)(void *), void *arg)
{
   MODEL_ENTRY(m);
   (*cb)(arg);
}

void get_instance_name(rt_scope_t *s, text_buf_t *tb)
{
   if (s->kind == SCOPE_ROOT)
      return;

   tree_t hier = tree_decl(s->where, 0);
   assert(tree_kind(hier) == T_HIER);

   switch (tree_subkind(hier)) {
   case T_ARCH:
      {
         tree_t unit = tree_ref(hier);

         get_instance_name(s->parent, tb);

         if (s->parent->kind != SCOPE_ROOT) {
            tree_t hier2 = tree_decl(s->parent->where, 0);
            assert(tree_kind(hier2) == T_HIER);

            if (tree_subkind(hier2) != T_COMPONENT) {
               tb_append(tb, ':');
               tb_istr(tb, tree_ident(s->where));
            }

            tb_append(tb, '@');
         }
         else
            tb_append(tb, ':');

         const char *arch = strchr(istr(tree_ident(unit)), '-') + 1;
         tb_printf(tb, "%s(%s)", istr(tree_ident2(unit)), arch);
      }
      break;

   case T_BLOCK:
   case T_FOR_GENERATE:
   case T_IF_GENERATE:
   case T_CASE_GENERATE:
      get_instance_name(s->parent, tb);
      tb_append(tb, ':');
      tb_printf(tb, "%s", istr(tree_ident(s->where)));
      break;

   case T_COMPONENT:
      get_instance_name(s->parent, tb);
      tb_printf(tb, ":%s", istr(tree_ident(s->where)));
      break;

   // TODO: Should Verilog hierarchy have the same format as VHDL ?
   case T_VERILOG:
      get_instance_name(s->parent, tb);
      tb_printf(tb, ":%s", istr(tree_ident(s->where)));
      break;

   default:
      should_not_reach_here();
   }

   tb_downcase(tb);
}

void get_path_name(rt_scope_t *s, text_buf_t *tb)
{
   if (s->kind == SCOPE_ROOT)
      return;

   get_path_name(s->parent, tb);

   if (s->parent->kind != SCOPE_ROOT) {
      tree_t hier = tree_decl(s->parent->where, 0);
      assert(tree_kind(hier) == T_HIER);

      if (tree_subkind(hier) == T_COMPONENT)
         return;   // Skip implicit block for components
   }

   tb_append(tb, ':');
   tb_istr(tb, tree_ident(s->where));
   tb_downcase(tb);
}

////////////////////////////////////////////////////////////////////////////////
// Entry points from compiled code

sig_shared_t *x_init_signal(int64_t count, uint32_t size, jit_scalar_t value,
                            bool scalar, sig_flags_t flags, tree_t where,
                            int32_t offset)
{
   TRACE("init signal %s count=%"PRIi64" size=%d value=%s flags=%x offset=%d",
         istr(tree_ident(where)), count, size,
         fmt_jit_value(value, scalar, size * count), flags, offset);

   rt_model_t *m = get_model();

   if (count > INT32_MAX)
      jit_msg(tree_loc(where), DIAG_FATAL, "signal %s has %"PRIi64
              " sub-elements which is greater than the maximum supported %d",
              istr(tree_ident(where)), count, INT32_MAX);

   const size_t datasz = MAX(3 * (size_t)count * size, 8);
   rt_signal_t *s = static_alloc(m, sizeof(rt_signal_t) + datasz);
   setup_signal(m, s, where, count, size, flags, offset);

   // The driving value area is also used to save the default value
   void *driving = s->shared.data + 2*s->shared.size;

   if (scalar) {
#define COPY_SCALAR(type) do {                  \
         type *pi = (type *)s->shared.data;     \
         type *pd = (type *)driving;            \
         for (int i = 0; i < count; i++)        \
            pi[i] = pd[i] = value.integer;      \
      } while (0)

      FOR_ALL_SIZES(size, COPY_SCALAR);
   }
   else {
      memcpy(s->shared.data, value.pointer, s->shared.size);
      memcpy(driving, value.pointer, s->shared.size);
   }

   return &(s->shared);
}

void x_drive_signal(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("drive signal %s+%d count=%d", istr(tree_ident(s->where)),
         offset, count);

   rt_model_t *m = get_model();
   rt_proc_t *proc = get_active_proc();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      rt_source_t *s;
      for (s = &(n->sources); s; s = s->chain_input) {
         if (s->tag == SOURCE_DRIVER && s->u.driver.proc == proc)
            break;
      }

      if (s == NULL) {
         s = add_source(m, n, SOURCE_DRIVER);
         s->u.driver.waveforms.value = alloc_value(m, n);
         s->u.driver.proc = proc;
      }

      count -= n->width;
      assert(count >= 0);
   }
}

void x_sched_process(int64_t delay)
{
   rt_proc_t *proc = get_active_proc();
   if (proc == NULL)
      return;    // May be called during constant folding

   TRACE("schedule process %s delay=%s", istr(proc->name), trace_time(delay));

   check_delay(delay);
   deltaq_insert_proc(get_model(), delay, proc);
}

void x_sched_inactive(void)
{
   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();

   TRACE("schedule process %s in inactive region", istr(proc->name));

   keep_violations(m, proc);   // Not an event control

   set_pending(&proc->wakeable);

   if (proc->fork != NULL)
      proc->fork->keep = true;

   if (proc->wakeable.reactive)
      deferq_do(&m->reinactiveq, async_run_process, proc);
   else {
      deferq_do(&m->inactiveq, async_run_process, proc);
      m->next_is_delta = true;
   }
}

void x_sched_waveform_s(sig_shared_t *ss, uint32_t offset, uint64_t scalar,
                        int64_t after, int64_t reject)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("sched waveform %pI+%d value=%"PRIi64" after=%s reject=%s",
         tree_ident(s->where), offset, scalar, trace_time(after),
         trace_time(reject));

   rt_proc_t *proc = get_active_proc();

   check_delay(after);
   check_postponed(after, proc);
   check_reject_limit(s, after, reject);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, 1);

   sched_driver(m, n, after, reject, &scalar, proc);
}

void x_sched_waveform_s0(sig_shared_t *ss, uint32_t offset, uint64_t scalar)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("sched waveform %pI+%d value=%"PRIi64" after=0fs reject=0fs",
         tree_ident(s->where), offset, scalar);

   rt_proc_t *proc = get_active_proc();
   check_postponed(0, proc);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, 1);

   sched_driver(m, n, 0, 0, &scalar, proc);
}

void x_sched_waveform(sig_shared_t *ss, uint32_t offset, void *values,
                      int32_t count, int64_t after, int64_t reject)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("sched waveform %pI+%d value=%s count=%d after=%s reject=%s",
         tree_ident(s->where), offset,
         fmt_values(values, count * s->nexus.size),
         count, trace_time(after), trace_time(reject));

   rt_proc_t *proc = get_active_proc();

   check_delay(after);
   check_postponed(after, proc);
   check_reject_limit(s, after, reject);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   char *vptr = values;
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      sched_driver(m, n, after, reject, vptr, proc);
      vptr += n->width * n->size;
   }
}

void x_transfer_signal(sig_shared_t *target_ss, uint32_t toffset,
                       sig_shared_t *source_ss, uint32_t soffset,
                       int32_t count, int64_t after, int64_t reject)
{
   rt_signal_t *target = container_of(target_ss, rt_signal_t, shared);
   rt_signal_t *source = container_of(source_ss, rt_signal_t, shared);

   TRACE("transfer signal %s+%d to %s+%d count=%d",
         istr(tree_ident(source->where)), soffset,
         istr(tree_ident(target->where)), toffset, count);

   rt_proc_t *proc = get_active_proc();

   if (after >= 0) {
      check_delay(after);
      check_postponed(after, proc);
      check_reject_limit(target, after, reject);
   }

   rt_model_t *m = get_model();

   if (after == TRANSFER_SWITCH) {
      assert(count == 1);
      set_switch(m, split_nexus(m, target, toffset, 1),
                 split_nexus(m, source, soffset, 1), proc, reject);
      return;
   }

   rt_transfer_t *t = static_alloc(m, sizeof(rt_transfer_t));
   t->proc   = proc;
   t->target = split_nexus(m, target, toffset, count);
   t->source = split_nexus(m, source, soffset, count);
   t->count  = count;
   t->after  = after;
   t->reject = reject;
   t->delays = NULL;
   t->chain  = NULL;
   t->offset = 0;

   if (after <= TRANSFER_INPUT) {
      if (m->ports == NULL)
         m->ports = hash_new(256);

      rt_signal_t *port = after == TRANSFER_INPUT ? target : source;
      t->offset = after == TRANSFER_INPUT ? toffset : soffset;
      t->chain  = hash_get(m->ports, port);
      hash_put(m->ports, port, t);
   }

   t->wakeable.kind      = W_TRANSFER;
   t->wakeable.postponed = false;
   t->wakeable.pending   = false;
   t->wakeable.delayed   = false;

   if (after < 0) {
      t->wakeable.reschedule = proc->wakeable.reschedule;
      t->wakeable.reactive   = proc->wakeable.reactive;
   }

   for (rt_nexus_t *n = t->source; count > 0; n = n->chain) {
      sched_event(m, &(n->pending), &(t->wakeable));

      if (!t->wakeable.pending) {
         // Schedule initial update immediately
         deferq_do(t->wakeable.reschedule ? &m->reschedq : &m->procq,
                   async_transfer_signal, t);
         t->wakeable.pending = true;
      }

      count -= n->width;
      assert(count >= 0);
   }
}

jit_t *model_get_jit(rt_model_t *m)
{
   return m->jit;
}

int64_t *model_port_delay(rt_model_t *m, rt_signal_t *s, int offset)
{
   // The delays for each transition of a bit of a port or NULL if the port
   // does not have its own signal

   if (m->ports == NULL || offset < 0)
      return NULL;

   rt_transfer_t *t = hash_get(m->ports, s);
   while (t != NULL && (offset < t->offset || offset >= t->offset + t->count))
      t = t->chain;

   if (t == NULL)
      return NULL;

   if (t->delays == NULL) {
      rt_signal_t *target = t->target->signal;
      const int first = t->target->offset / t->target->size;
      for (int i = 0; i < t->count; i++)
         split_nexus(m, target, first + i, 1);

      t->delays = static_alloc(m, t->count * sizeof(rt_port_delay_t));
      memset(t->delays, '\0', t->count * sizeof(rt_port_delay_t));

      rt_nexus_t *n = t->target;
      for (int i = 0; i < t->count; i++, n = n->chain) {
         const rt_source_t *d = find_driver(n, t->proc);
         t->delays[i].last = d->u.driver.waveforms.value.bytes[0];
      }
   }

   return t->delays[offset - t->offset].values;
}

int32_t x_test_net_event(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("_test_net_event %s offset=%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   int32_t result = 0;
   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      if (n->last_event == m->now && n->event_delta == m->iteration) {
         result = 1;
         break;
      }

      count -= n->width;
      assert(count >= 0);
   }

   if (ss->size == s->nexus.size) {
      assert(!(ss->flags & SIG_F_CACHE_EVENT));   // Should have taken fast-path
      ss->flags |= SIG_F_CACHE_EVENT | (result ? SIG_F_EVENT_FLAG : 0);
      s->nexus.flags |= NET_F_CACHE_EVENT;
      APUSH(m->eventsigs, s);
   }

   return result;
}

int32_t x_test_net_active(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("_test_net_active %s offset=%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      if (nexus_active(m, n))
         return 1;

      count -= n->width;
      assert(count >= 0);
   }

   return 0;
}

void x_sched_event(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("schedule event %s+%d count=%d", istr(tree_ident(s->where)),
         offset, count);

   rt_wakeable_t *obj = get_active_wakeable();

   rt_model_t *m = get_model();

   if (obj->kind == W_PROC && obj->armed) {
      // The process only waits for its trigger: this is a signal which is
      // used by the body, see vlog_lower_inputs
      if (m->idle_skip == IDLE_RUN)
         return;

      rt_proc_t *proc = container_of(obj, rt_proc_t, wakeable);
      if (proc->idle == NULL) {
         proc->idle = xcalloc(sizeof(rt_idle_t));
         proc->idle->input.kind = W_INPUT;
      }

      obj = &(proc->idle->input);
   }

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      sched_event(m, &(n->pending), obj);

      count -= n->width;
      assert(count >= 0);
   }
}

void x_clear_event(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("clear event %s+%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   rt_model_t *m = get_model();
   rt_proc_t *proc = get_active_proc();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      clear_event(m, &(n->pending), &(proc->wakeable));

      count -= n->width;
      assert(count >= 0);
   }
}

static void observe_active(rt_nexus_t *n)
{
   // Transactions which do not change the value of a driver must
   // propagate from the ports that are sources of this nexus

   n->flags |= NET_F_EFFECTIVE;

   if (n->n_sources > 0) {
      for (rt_source_t *s = &(n->sources); s; s = s->chain_input) {
         if (s->tag == SOURCE_PORT
             && !(s->u.port.input->flags & NET_F_EFFECTIVE))
            observe_active(s->u.port.input);
      }
   }
}

void x_sched_active(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("schedule active %s+%d count=%d", istr(tree_ident(s->where)),
         offset, count);

   rt_wakeable_t *obj = get_active_wakeable();
   rt_model_t *m = get_model();

   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      // TODO: it would be better to use a separate pending list for this
      rt_source_t *src = static_alloc(m, sizeof(rt_source_t));
      src->tag          = SOURCE_ACTIVE;
      src->chain_output = n->outputs;
      src->u.wakeable   = obj;

      n->outputs = src;
      observe_active(n);

      count -= n->width;
      assert(count >= 0);
   }
}

void x_enable_trigger(rt_trigger_t *trigger)
{
   TRACE("enable trigger %p", trigger);

   rt_wakeable_t *obj = get_active_wakeable();
   rt_model_t *m = get_model();

   keep_trigger(m, trigger);
   sched_event(m, &(trigger->pending), obj);

   if (obj->kind == W_PROC) {
      rt_proc_t *proc = container_of(obj, rt_proc_t, wakeable);
      if (proc->fork != NULL)
         proc->fork->armed = trigger;
      else if (model_thread(m)->tlab == NULL)
         obj->armed = 1;   // Static sensitivity set during reset
   }
}

void x_disable_trigger(rt_trigger_t *trigger)
{
   TRACE("disable trigger %p", trigger);

   rt_wakeable_t *obj = get_active_wakeable();
   rt_model_t *m = get_model();

   clear_event(m, &(trigger->pending), obj);

   if (obj->kind == W_PROC) {
      rt_proc_t *proc = container_of(obj, rt_proc_t, wakeable);
      if (proc->fork != NULL)
         proc->fork->armed = NULL;
   }
}

void x_enter_state(int32_t state, bool strong)
{
   rt_wakeable_t *obj = get_active_wakeable();
   assert(obj->kind == W_PROPERTY);

   rt_prop_t *prop = container_of(obj, rt_prop_t, wakeable);
   mask_set(&prop->newstate, state);
   prop->strong |= strong;
}

void x_alias_signal(sig_shared_t *ss, uint32_t offset, tree_t where)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("alias signal %s+%u to %s", istr(tree_ident(s->where)), offset,
         istr(tree_ident(where)));

   rt_alias_t *a = xcalloc(sizeof(rt_alias_t));
   a->where  = where;
   a->signal = s;
   a->offset = offset;

   model_thread_t *thread = model_thread(get_model());
   APUSH(thread->active_scope->aliases, a);
}

int64_t x_last_event(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("_last_event %s offset=%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   int64_t last = TIME_HIGH;

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      if (n->last_event <= m->now)
         last = MIN(last, m->now - n->last_event);

      count -= n->width;
      assert(count >= 0);
   }

   return last;
}

int64_t x_last_active(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("_last_active %s offset=%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   int64_t last = TIME_HIGH;

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      last = MIN(last, nexus_last_active(m, n));

      count -= n->width;
      assert(count >= 0);
   }

   return last;
}

void x_map_signal(sig_shared_t *src_ss, uint32_t src_offset,
                  sig_shared_t *dst_ss, uint32_t dst_offset, uint32_t count)
{
   rt_signal_t *src_s = container_of(src_ss, rt_signal_t, shared);
   RT_LOCK(src_s->lock);

   rt_signal_t *dst_s = container_of(dst_ss, rt_signal_t, shared);
   RT_LOCK(dst_s->lock);

   TRACE("map signal %s+%d to %s+%d count %d",
         istr(tree_ident(src_s->where)), src_offset,
         istr(tree_ident(dst_s->where)), dst_offset, count);

   assert(src_s != dst_s);

   rt_model_t *m = get_model();

   rt_nexus_t *src_n = split_nexus(m, src_s, src_offset, count);
   rt_nexus_t *dst_n = split_nexus(m, dst_s, dst_offset, count);

   while (count > 0) {
      if (src_n->width > dst_n->width)
         clone_nexus(m, src_n, dst_n->width);
      else if (src_n->width < dst_n->width)
         clone_nexus(m, dst_n, src_n->width);

      assert(src_n->width == dst_n->width);
      assert(src_n->size == dst_n->size);

      // Effective value updates must propagate through ports
      src_n->flags |= (dst_n->flags & NET_F_EFFECTIVE);
      dst_n->flags |= (src_n->flags & NET_F_EFFECTIVE);

      rt_source_t *port = add_source(m, dst_n, SOURCE_PORT);
      port->u.port.input = src_n;

      port->chain_output = src_n->outputs;
      src_n->outputs = port;

      update_rank(dst_n, src_n->rank + 1);

      count -= src_n->width;
      assert(count >= 0);

      src_n = src_n->chain;
      dst_n = dst_n->chain;
   }
}

void x_map_const(sig_shared_t *ss, uint32_t offset,
                 const uint8_t *values, uint32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("map const %s to %s+%d count %d", fmt_values(values, count),
         istr(tree_ident(s->where)), offset, count);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      const size_t valuesz = n->size * n->width;
      memcpy(nexus_effective(n), values, valuesz);
      memcpy(nexus_initial(n), values, valuesz);

      n->flags |= NET_F_HAS_INITIAL;
      values += valuesz;

      count -= n->width;
      assert(count >= 0);
   }
}

void x_push_scope(tree_t where, int32_t size, rt_scope_kind_t kind)
{
   TRACE("push scope %s size=%d kind=%d", istr(tree_ident(where)), size, kind);

   rt_model_t *m = get_model();
   model_thread_t *thread = model_thread(m);

   ident_t name;
   if (thread->active_scope && thread->active_scope->kind == SCOPE_ARRAY)
      name = ident_sprintf("%s(%d)", istr(thread->active_scope->name),
                           thread->active_scope->children.count);
   else if (thread->active_scope && thread->active_scope->kind == SCOPE_RECORD)
      name = ident_prefix(thread->active_scope->name, tree_ident(where), '.');
   else
      name = tree_ident(where);

   rt_scope_t *s = xcalloc(sizeof(rt_scope_t));
   s->where    = where;
   s->name     = name;
   s->kind     = kind;
   s->parent   = thread->active_scope;
   s->size     = size;
   s->privdata = MPTR_INVALID;

   if (kind != SCOPE_PACKAGE) {
      type_t type = tree_type(where);
      assert(type_is_composite(type));

      int depth;
      type_t resolved = resolved_subtype_of(type, &depth);
      if (resolved != NULL
          && (kind == SCOPE_RECORD ? type_is_record(resolved) : depth == 0))
         s->flags |= SCOPE_F_RESOLVED;
   }

   thread->active_scope = s;
}

void x_pop_scope(void)
{
   rt_model_t *m = get_model();
   model_thread_t *thread = model_thread(m);

   rt_scope_t *pop = thread->active_scope, *old = pop->parent;

   TRACE("pop scope %s", istr(tree_ident(pop->where)));

   int offset = INT_MAX;
   for (int i = 0; i < pop->children.count; i++)
      offset = MIN(offset, pop->children.items[i]->offset);
   for (int i = 0; i < pop->signals.count; i++)
      offset = MIN(offset, pop->signals.items[i]->offset);
   pop->offset = offset;

   thread->active_scope = old;

   if (pop->kind == SCOPE_PACKAGE)
      pop->parent = m->root;   // Always attach packages to root scope

   APUSH(pop->parent->children, pop);
}

bool x_driving(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("_driving %s offset=%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   int ntotal = 0, ndriving = 0;
   bool found = false;
   rt_model_t *m = get_model();
   rt_proc_t *proc = get_active_proc();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      if (n->n_sources > 0) {
         rt_source_t *src = find_driver(n, proc);
         if (src != NULL) {
            if (!src->disconnected) ndriving++;
            found = true;
         }
      }

      ntotal++;
      count -= n->width;
      assert(count >= 0);
   }

   if (!found)
      jit_msg(NULL, DIAG_FATAL, "process %s does not contain a driver for %s",
              istr(proc->name), istr(tree_ident(s->where)));

   return ntotal == ndriving;
}

void *x_driving_value(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   RT_LOCK(s->lock);

   TRACE("driving value %s offset=%d count=%d", istr(tree_ident(s->where)),
         offset, count);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);

   rt_proc_t *proc = get_active_proc();
   if (proc->wakeable.reschedule) {   // Called in output conversion
      if (n->flags & NET_F_EFFECTIVE)
         return nexus_driving(n);
      else
         return nexus_effective(n);
   }

   void *result = tlab_alloc(model_thread(m)->tlab, s->shared.size);

   uint8_t *p = result;
   for (; count > 0; n = n->chain) {
      rt_source_t *src = find_driver(n, proc);
      if (src == NULL)
         jit_msg(NULL, DIAG_FATAL, "process %s does not contain a driver "
                 "for %s", istr(proc->name), istr(tree_ident(s->where)));

      const uint8_t *driving = NULL;
      if (n->flags & NET_F_FAST_DRIVER)
         driving = nexus_effective(n);
      else if (is_null_transaction(&(src->u.driver.waveforms)))
         jit_msg(NULL, DIAG_FATAL, "the driver for %s in process %s is "
                 "disconnected", istr(tree_ident(s->where)),
                 istr(proc->name));
      else
         driving = value_ptr(n, &(src->u.driver.waveforms.value));

      memcpy(p, driving, n->width * n->size);
      p += n->width * n->size;

      count -= n->width;
      assert(count >= 0);
   }

   return result;
}

void x_disconnect(sig_shared_t *ss, uint32_t offset, int32_t count,
                  int64_t after, int64_t reject)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   TRACE("_disconnect %s+%d len=%d after=%s reject=%s",
         istr(tree_ident(s->where)), offset, count, trace_time(after),
         trace_time(reject));

   rt_proc_t *proc = get_active_proc();

   check_postponed(after, proc);
   check_reject_limit(s, after, reject);

   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   for (; count > 0; n = n->chain) {
      count -= n->width;
      assert(count >= 0);

      sched_disconnect(m, n, after, reject, proc);
   }
}

void x_sched_force(sig_shared_t *ss, uint32_t offset, int32_t count,
                   void *values)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   TRACE("schedule force signal %s+%d value=%s count=%d",
         istr(tree_ident(s->where)), offset, fmt_values(values, count), count);

   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();

   check_postponed(0, proc);

   sched_force(m, s, values, offset, count);
}

void x_sched_release(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   TRACE("schedule release signal %s+%d count=%d",
         istr(tree_ident(s->where)), offset, count);

   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();

   check_postponed(0, proc);

   sched_release(m, s, offset, count);
}

void x_force_signal(sig_shared_t *ss, uint32_t offset, int32_t count,
                    void *values, void *context, int32_t site)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();

   check_postponed(0, proc);

   force_from_site(m, s, values, offset, count, context, site);
}

void x_release_signal(sig_shared_t *ss, uint32_t offset, int32_t count,
                      release_mode_t mode)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();

   check_postponed(0, proc);

   release_signal(m, s, offset, count, mode);
}

void x_deposit_signal(sig_shared_t *ss, uint32_t offset, int32_t count,
                      void *values)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   rt_model_t *m = get_model();

   deposit_signal(m, s, values, offset, count);
}

void x_sched_deposit(sig_shared_t *ss, uint32_t offset, int32_t count,
                     void *values, int64_t after)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   rt_model_t *m = get_model();

   sched_deposit(m, s, values, offset, count, after, true);
}

void x_put_driver(sig_shared_t *ss, uint32_t offset, int32_t count,
                  void *values)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   TRACE("put driver %s+%d value=%s count=%d", istr(tree_ident(s->where)),
         offset, fmt_values(values, count * s->nexus.size), count);

   rt_proc_t *proc = get_active_proc();
   rt_model_t *m = get_model();
   rt_nexus_t *n = split_nexus(m, s, offset, count);
   put_driver(m, n, count, values, proc);
}

void x_resolve_signal(sig_shared_t *ss, ffi_closure_t *closure, int32_t nlits,
                      int32_t flags)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   TRACE("resolve signal %pi", tree_ident(s->where));

   rt_model_t *m = get_model();
   s->resolution = memo_resolution_fn(m, s, closure, nlits, flags);

   // Copy R_IDENT into the nexus flags to avoid rt_resolve_nexus_fast
   // having to dereference the resolution pointer in the common case
   if (s->resolution->flags & R_IDENT) {
      s->shared.flags |= NET_F_R_IDENT;

      rt_nexus_t *n = &(s->nexus);
      for (int i = 0; i < s->n_nexus; i++, n = n->chain)
         n->flags |= NET_F_R_IDENT;
   }
}

void x_process_init(const ffi_closure_t *closure, tree_t where)
{
   rt_model_t *m = get_model();

   TRACE("init process %pi", jit_get_name(m->jit, closure->handle));

   rt_scope_t *s = model_thread(m)->active_scope;
   assert(s != NULL);
   assert(s->kind == SCOPE_INSTANCE);

   LOCAL_TEXT_BUF tb = tb_new();
   get_path_name(s, tb);

   rt_proc_t *p = xcalloc_flex(sizeof(rt_proc_t), closure->nargs - 1,
                               sizeof(jit_scalar_t));

   p->where    = where;
   p->scope    = s;
   p->privdata = mptr_new(m->mspace, "process privdata");

   ffi_copy_closure(&p->closure, closure);

   p->wakeable.kind      = W_PROC;
   p->wakeable.pending   = false;
   p->wakeable.postponed = false;
   p->wakeable.delayed   = false;

   setup_process(m, p, tb_get(tb));
   p->wakeable.comb = is_comb_proc(p);

   APUSH(s->procs, p);
}

static rt_message_t *copy_message(rt_model_t *m, const rt_message_t *msg)
{
   return new_message(m, msg->tag, msg->nwords, msg->words);
}

static void check_message_type(uint64_t expect, const rt_message_t *msg)
{
   if (expect != msg->tag)
      jit_msg(NULL, DIAG_FATAL, "type of the message in the mailbox is "
              "different from the type of the variable");
}

static void append_message(rt_queue_t *q, rt_message_t *msg)
{
   msg->next = NULL;
   *(q->tail) = msg;
   q->tail = &(msg->next);
   q->count++;
}

static rt_waiter_t *wait_for_queue(rt_queue_t *q)
{
   // Processes are resumed in the order of arrival

   rt_proc_t *proc = get_active_proc();
   if (proc == NULL)
      jit_msg(NULL, DIAG_FATAL, "cannot wait for a semaphore or mailbox in "
              "this context");

   rt_waiter_t *w = xcalloc(sizeof(rt_waiter_t));
   w->proc = proc;

   w->link = q->last;
   *(q->last) = w;
   q->last = &(w->next);

   rt_fork_t *f = get_fork(proc);
   f->queue  = q;
   f->waiter = w;
   return w;
}

static void resume_waiter(rt_model_t *m, rt_queue_t *q, rt_waiter_t *w)
{
   rt_proc_t *proc = w->proc;
   remove_waiter(q, w);
   wakeup_one(m, &(proc->wakeable));
}

static void send_message(rt_model_t *m, rt_queue_t *q, rt_message_t *msg)
{
   for (rt_waiter_t *w; (w = q->waiters) != NULL; ) {
      check_message_type(w->tag, msg);

      const bool peek = w->peek;
      w->proc->fork->message = peek ? copy_message(m, msg) : msg;
      resume_waiter(m, q, q->waiters);

      if (!peek)
         return;
   }

   append_message(q, msg);
}

static int64_t receive_message(rt_model_t *m, rt_queue_t *q, bool peek,
                               uint64_t tag, bool try)
{
   rt_message_t *msg = q->messages;
   if (msg == NULL) {
      if (!try) {
         rt_waiter_t *w = wait_for_queue(q);
         w->peek = peek;
         w->tag  = tag;
      }

      return 0;
   }
   else if (try && msg->tag != tag)
      return -1;

   check_message_type(tag, msg);

   free_message(m, m->message);
   m->message = NULL;

   if (peek)
      m->message = copy_message(m, msg);
   else {
      m->message = msg;

      if ((q->messages = msg->next) == NULL)
         q->tail = &(q->messages);
      q->count--;

      if (q->waiters != NULL) {
         // There is space for the message of the first process
         append_message(q, q->waiters->message);
         resume_waiter(m, q, q->waiters);
      }
   }

   return 1;
}

static rt_queue_t *get_queue(rt_model_t *m, int64_t id)
{
   if (id <= 0 || id > m->queues.count)
      jit_msg(NULL, DIAG_FATAL, "semaphore or mailbox is null");

   return m->queues.items[id - 1];
}

static rt_handle_t *get_handle(rt_model_t *m, int64_t id)
{
   if (id <= 0 || id > m->handles.count)
      jit_msg(NULL, DIAG_FATAL, "process is null");

   return AREF(m->handles, id - 1);
}

void x_unique_fail(unique_op_t op, object_t *where)
{
   rt_proc_t *proc = get_active_proc();
   if (proc == NULL)
      return;   // May be called during constant folding

   rt_model_t *m = get_model();
   record_effect(m);

   for (unsigned i = 0; i < m->violations.count; i++) {
      const violation_t *v = &(m->violations.items[i]);
      if (v->proc == proc && v->where == where && v->op == op)
         return;
   }

   if (m->violations.count == 0)
      deferq_do(&m->observedq, async_report_violations, NULL);

   violation_t new = {
      .proc  = proc,
      .scope = get_active_scope(m),
      .where = where,
      .op    = op,
   };
   APUSH(m->violations, new);
}

void x_sva_op(sva_op_t op, jit_scalar_t *args)
{
   // The first element of the array is the operation and the result is
   // returned in its place

   rt_model_t *m = get_model();
   rt_check_t *c = args[1].pointer;
   int64_t result = 0;

   switch (op) {
   case SVA_NEW:
      args[0].pointer = new_check(m, args[1].pointer, args[2].integer);
      return;

   case SVA_RANGE:
      c->min = args[2].integer;
      c->max = args[3].integer;
      break;

   case SVA_PUSH:
      sva_push(c->prop, args[2].integer, c->min, c->max);
      break;

   case SVA_FINISH:
      if (!sva_finish(c->prop)) {
         c->dead = true;
         warn_at(vlog_loc(c->where), "sorry, %s is not checked as it does "
                 "not need a tick of the clock", check_name(c));
      }
      break;

   case SVA_WATCH:
      watch_samples(m, args[1].pointer, args[2].integer);
      break;

   case SVA_SAMPLE:
      args[0].pointer = get_samples(m, args[1].pointer, args[2].pointer,
                                    args[3].integer);
      return;

   case SVA_VALUES:
      sva_set_values(c->prop, args[2].integer, args[3].integer);
      break;

   case SVA_STEP:
      result = step_check(m, c);
      break;

   case SVA_WAIT:
      result = commit_check(m, c);
      break;

   case SVA_NEXT:
      result = next_action(c);
      break;

   case SVA_DISABLE:
      disable_check(m, args[1].pointer, args[2].integer != 0);
      break;

   case SVA_NOW:
      result = m->now;
      break;

   case SVA_CONTROL:
      control_checks(m, vlog_from_object(args[1].pointer));
      break;
   }

   args[0].integer = result;
}

void x_queue_op(queue_op_t op, jit_scalar_t *args)
{
   // The first element of the array is the operation and the results are
   // returned in the first two

   rt_model_t *m = get_model();
   const int64_t arg0 = args[1].integer;
   const int64_t arg1 = args[2].integer;
   const int64_t arg2 = args[3].integer;

   TRACE("queue op=%d args=%"PRIi64",%"PRIi64",%"PRIi64, op, arg0, arg1,
         arg2);

   int64_t result = 0;

   switch (op) {
   case QUEUE_NEW:
      {
         // The first argument is the number of keys or the capacity
         if (arg0 < 0)
            jit_msg(NULL, DIAG_FATAL, "argument of method new is negative");

         rt_queue_t *q = new_queue();
         if (arg1)
            q->bound = arg0;
         else
            q->count = arg0;

         APUSH(m->queues, q);
         result = m->queues.count;
      }
      break;

   case QUEUE_ADD:
      APUSH(m->msgbuf, args[1].integer);
      APUSH(m->msgbuf, args[4].integer);
      break;

   case QUEUE_PUT:
      {
         rt_message_t *msg =
            new_message(m, arg1, m->msgbuf.count, m->msgbuf.items);
         ARESIZE(m->msgbuf, 0);

         rt_queue_t *q = get_queue(m, arg0);
         if (q->bound == 0 || q->count < q->bound) {
            send_message(m, q, msg);
            result = 1;
         }
         else if (arg2)
            free_message(m, msg);
         else
            wait_for_queue(q)->message = msg;
      }
      break;

   case QUEUE_GET:
   case QUEUE_PEEK:
      result = receive_message(m, get_queue(m, arg0), op == QUEUE_PEEK, arg1,
                               arg2);
      break;

   case QUEUE_RESUME:
      {
         rt_fork_t *f = get_fork(get_active_proc());
         free_message(m, m->message);
         m->message = f->message;
         f->message = NULL;
      }
      break;

   case QUEUE_WORD:
      assert(m->message != NULL && arg0 * 2 + 1 < m->message->nwords);
      args[0].integer = m->message->words[arg0 * 2];
      args[1].integer = m->message->words[arg0 * 2 + 1];
      return;

   case QUEUE_NUM:
      result = get_queue(m, arg0)->count;
      break;

   case QUEUE_GET_KEYS:
      {
         rt_queue_t *q = get_queue(m, arg0);
         if (arg1 < 0)
            jit_msg(NULL, DIAG_FATAL, "number of keys is negative");
         else if (q->count >= arg1) {
            q->count -= arg1;
            result = 1;
         }
         else if (!arg2)
            wait_for_queue(q)->keys = arg1;
      }
      break;

   case QUEUE_PUT_KEYS:
      {
         rt_queue_t *q = get_queue(m, arg0);
         if (arg1 < 0)
            jit_msg(NULL, DIAG_FATAL, "number of keys is negative");

         q->count += arg1;

         for (rt_waiter_t *w = q->waiters, *next; w; w = next) {
            next = w->next;
            if (w->keys <= q->count) {
               q->count -= w->keys;
               resume_waiter(m, q, w);
            }
         }
      }
      break;

   case OBJECT_WAIT:
      {
         // The argument is false the first time a statement waits
         if (m->objects == NULL)
            m->objects = new_queue();

         wait_for_queue(m->objects);

         if (arg0)
            m->nwaits++;
      }
      break;

   case OBJECT_RESUME:
      {
         rt_proc_t *proc = get_active_proc();
         if (proc->fork->queue != NULL)
            leave_queue(m, proc);   // Resumed by a signal
      }
      break;

   case OBJECT_STAMP:
      result = ((uint64_t)m->now << 16) | ((arg0 + 1) & 0xffff);
      break;

   case OBJECT_TRIGGERED:
      {
         const uint64_t now = (uint64_t)m->now << 16;
         result = arg0 != 0 && ((uint64_t)arg0 ^ now) >> 16 == 0;
      }
      break;

   case PROCESS_SELF:
      {
         rt_proc_t *proc = get_active_proc();
         if (proc == NULL)
            break;   // Null object

         rt_fork_t *f = get_fork(proc);
         if (f->handle == 0) {
            const rt_handle_t new = {
               .proc  = proc,
               .queue = new_queue(),
               .state = PROCESS_RUNNING,
            };
            APUSH(m->handles, new);
            f->handle = m->handles.count;
         }

         result = f->handle;
      }
      break;

   case PROCESS_STATUS:
      {
         const rt_handle_t *h = get_handle(m, arg0);
         if (h->proc == NULL)
            result = h->state;
         else if (h->proc == get_active_proc())
            result = PROCESS_RUNNING;
         else
            result = PROCESS_WAITING;
      }
      break;

   case PROCESS_KILL:
      result = !kill_handle(m, get_handle(m, arg0));
      if (result == 0 && arg1)
         jit_msg(NULL, DIAG_FATAL, "sorry, a process cannot be terminated by "
                 "a function that it calls");
      break;

   case PROCESS_AWAIT:
      {
         rt_handle_t *h = get_handle(m, arg0);
         if (h->proc == NULL)
            result = 1;
         else if (h->proc == get_active_proc())
            jit_msg(NULL, DIAG_FATAL, "a process cannot wait for itself");
         else
            wait_for_queue(h->queue);
      }
      break;

   default:
      should_not_reach_here();
   }

   args[0].integer = result;
}

void x_fork_process(const ffi_closure_t *closure)
{
   rt_model_t *m = get_model();
   rt_proc_t *parent = get_active_proc();
   if (parent == NULL)
      jit_msg(NULL, DIAG_FATAL, "cannot start a process in this context");

   TRACE("fork process %pi", jit_get_name(m->jit, closure->handle));

   rt_proc_t *p = xcalloc_flex(sizeof(rt_proc_t), closure->nargs - 1,
                               sizeof(jit_scalar_t));
   p->where         = parent->where;
   p->name          = parent->name;
   p->scope         = parent->scope;
   p->privdata      = mptr_new(m->mspace, "process privdata");
   p->wakeable.kind = W_PROC;
   p->wakeable.reactive = parent->wakeable.reactive;

   ffi_copy_closure(&p->closure, closure);

   rt_fork_t *f = get_fork(p);
   f->parent = parent;
   f->serial = m->fork_serial++;

   APUSH(get_fork(parent)->children, p);

   // Capture the variables of the parent process now
   model_thread_t *thread = model_thread(m);
   thread->active_obj = &(p->wakeable);

   jit_scalar_t state = { .pointer = NULL }, result;
   tlab_t tlab = jit_null_tlab(m->jit);

   if (jit_call_closure(m->jit, &p->closure, &result, state, &tlab))
      *mptr_get(p->privdata) = result.pointer;
   else
      m->force_stop = true;

   thread->active_obj = &(parent->wakeable);

   // Runs after the parent is suspended
   if (p->wakeable.reactive)
      deferq_do(&m->reactiveq, async_run_process, p);
   else {
      deferq_do(&m->procq, async_run_process, p);
      m->next_is_delta = true;
   }

   set_pending(&p->wakeable);
}

static void leave_fork(rt_model_t *m, rt_proc_t *child, int64_t status)
{
   // Terminate all processes started by the same fork as this one

   rt_proc_t *parent = child->fork->parent;
   rt_join_t *join = child->fork->join;
   join->refs++;

   proc_list_t *list = &(parent->fork->children);
   for (int i = list->count - 1; i >= 0; i--) {
      if (list->items[i]->fork->join == join)
         kill_process(m, list->items[i]);
   }

   if (join->waiter != NULL) {
      join->waiter->fork->status = status;
      wakeup_one(m, &(join->waiter->wakeable));
      join->waiter = NULL;
   }

   join->remaining = 0;

   if (--(join->refs) == 0)
      free(join);

   if (parent->fork->waiting) {
      // Only possible if the parent did not wait for the join
      for (int i = 0; i < list->count; i++) {
         if (!list->items[i]->fork->adopted)
            return;
      }

      parent->fork->waiting = false;
      wakeup_one(m, &(parent->wakeable));
   }
}

static rt_proc_t *find_block(const proc_list_t *list, int64_t number)
{
   for (int i = 0; i < list->count; i++) {
      rt_proc_t *p = list->items[i];
      if (p->fork == NULL)
         continue;
      else if (p->fork->block == number)
         return p;

      rt_proc_t *child = find_block(&(p->fork->children), number);
      if (child != NULL)
         return child;
   }

   return NULL;
}

static void stop_block(rt_model_t *m, rt_scope_t *s, int64_t number)
{
   rt_proc_t *p;
   while ((p = find_block(&(s->procs), number)) != NULL)
      leave_fork(m, p, 0);

   if (number & DISABLE_GLOBAL) {
      for (int i = 0; i < s->children.count; i++)
         stop_block(m, s->children.items[i], number);
   }
}

int64_t x_fork_control(fork_op_t op, int64_t arg0, int64_t arg1)
{
   rt_model_t *m = get_model();
   rt_proc_t *proc = get_active_proc();
   if (proc == NULL)
      return 0;

   rt_fork_t *f = get_fork(proc);

   TRACE("fork control op=%d args=%"PRIi64",%"PRIi64, op, arg0, arg1);

   switch (op) {
   case FORK_JOIN:
      {
         // The first argument is the number of processes started and the
         // second how many of these must finish
         rt_join_t *join = xcalloc(sizeof(rt_join_t));
         join->waiter    = arg1 > 0 ? proc : NULL;
         join->remaining = arg1;
         join->refs      = arg0;

         assert(arg0 > 0 && arg0 <= f->children.count);
         for (int i = f->children.count - arg0; i < f->children.count; i++)
            f->children.items[i]->fork->join = join;
      }
      return 0;

   case FORK_EXIT:
      f->done = true;
      return 0;

   case FORK_WAIT:
      for (int i = 0; i < f->children.count; i++) {
         if (!f->children.items[i]->fork->adopted) {
            f->waiting = true;
            return 1;
         }
      }
      return 0;

   case FORK_MARK:
      return m->fork_serial;

   case FORK_DISABLE:
      for (int i = f->children.count - 1; i >= 0; i--) {
         rt_proc_t *child = f->children.items[i];
         if (child->fork->serial >= arg0
             && (child->fork->report == REPORT_NONE || arg1))
            kill_process(m, child);
      }
      return 0;

   case FORK_LEAVE:
      {
         // The first argument is the number of nested forks to leave and
         // the second is a value passed to the process which resumes
         rt_proc_t *child = proc;
         for (int i = 1; i < arg0; i++)
            child = child->fork->parent;

         leave_fork(m, child, arg1);
      }
      return 0;

   case FORK_STATUS:
      {
         const int64_t status = f->status;
         f->status = 0;
         return status;
      }

   case FORK_REPORT:
      {
         rt_proc_t *child = f->children.items[f->children.count - 1];
         child->fork->report = arg1 ? REPORT_FINAL : REPORT_OBSERVED;
         child->fork->adopted = true;   // Ignored by wait fork
      }
      return 0;

   case FORK_END:
      {
         finish_handle(m, proc);

         rt_scope_t *s = program_scope(proc->scope);
         if (s->n_initial == 1)
            end_program(m, s);
         else if (s->n_initial > 1)
            s->n_initial--;
      }
      return 0;

   case FORK_KILL:
      if (!proc->wakeable.reactive)
         return 0;   // Has no effect outside of a program

      end_program(m, program_scope(proc->scope));
      return 1;

   case FORK_BLOCK:
      assert(arg1 > 0 && arg1 <= f->children.count);
      for (int i = f->children.count - arg1; i < f->children.count; i++)
         f->children.items[i]->fork->block = arg0;
      return 0;

   case FORK_STOP:
      // True if the active process was terminated too
      if (arg0 & DISABLE_GLOBAL) {
         stop_block(m, m->root, arg0);   // Called from any instance
         return f->killed;
      }

      for (rt_scope_t *s = proc->scope; s != NULL; s = s->parent) {
         stop_block(m, s, arg0);

         if (s->kind != SCOPE_INSTANCE)
            break;

         vlog_node_t body = vlog_block_body(s->where);
         if (body == NULL || !(vlog_flags(body) & VLOG_F_GENERATE))
            break;   // Blocks have different numbers only inside a module
      }
      return f->killed;

   default:
      should_not_reach_here();
   }
}

static void trigger_named_event(rt_model_t *m, rt_signal_t *s, uint32_t offset)
{
   // The value of a named event changes each time it is triggered so that
   // it is the same as any other variable for the processes that wait

   RT_LOCK(s->lock);

   rt_nexus_t *n = split_nexus(m, s, offset, 1);
   assert(n->size == 1);

   uint8_t *eff = nexus_effective(n), *last = nexus_last_value(n);
   *last = *eff;
   *eff ^= 1;

   m->trigger_epoch++;

   n->last_event = m->now;
   n->event_delta = m->iteration;

   if (n->flags & NET_F_CACHE_EVENT)
      n->signal->shared.flags |= SIG_F_EVENT_FLAG;

   wakeup_all(m, &(n->pending));
}

static void async_named_event(rt_model_t *m, void *arg)
{
   named_event_t *ne = arg;
   trigger_named_event(m, ne->signal, ne->offset);
   free(ne);
}

int32_t x_trigger_count(rt_trigger_t *trigger)
{
   keep_trigger(get_model(), trigger);

   return trigger->count & INT32_MAX;
}

static void async_delayed_event(rt_model_t *m, void *arg)
{
   // Triggered after the processes that run at this time
   deferq_do(&m->nonblockq, async_named_event, arg);
}

void x_trigger_event(sig_shared_t *ss, uint32_t offset, int64_t after)
{
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);
   rt_model_t *m = get_model();

   TRACE("trigger event %pI+%d after=%"PRIi64, tree_ident(s->where), offset,
         after);

   if (after < 0) {   // Blocking
      trigger_named_event(m, s, offset);
      return;
   }

   named_event_t *ne = xcalloc(sizeof(named_event_t));
   ne->signal = s;
   ne->offset = offset;

   if (after == 0)
      deferq_do(&m->nonblockq, async_named_event, ne);
   else {
      check_delay(after);
      model_set_timeout_cb(m, m->now + after, async_delayed_event, ne);
   }
}

void *x_function_trigger(jit_handle_t handle, unsigned nargs,
                         const jit_scalar_t *args)
{
   rt_model_t *m = get_model();

   uint64_t hash = mix_bits_32(handle);
   for (int i = 0; i < nargs; i++)
      hash ^= mix_bits_64(args[i].integer);

   TRACE("function trigger %s nargs=%u hash=%"PRIx64,
         istr(jit_get_name(m->jit, handle)), nargs, hash);

   return new_trigger(m, FUNC_TRIGGER, hash, handle, nargs, args);
}

rt_trigger_t *x_or_trigger(rt_trigger_t *left, rt_trigger_t *right)
{
   rt_model_t *m = get_model();

   uint64_t hash = mix_bits_64(left) ^ mix_bits_64(right);

   TRACE("or trigger %p %p hash=%"PRIx64, left, right, hash);

   const jit_scalar_t args[] = {
      { .pointer = left < right ? left : right },
      { .pointer = left < right ? right : left }
   };

   return new_trigger(m, OR_TRIGGER, hash, JIT_HANDLE_INVALID, 2, args);
}

void *x_cmp_trigger(sig_shared_t *ss, uint32_t offset, int64_t right)
{
   rt_model_t *m = get_model();
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   uint64_t hash = mix_bits_64(s) ^ mix_bits_32(offset) ^ mix_bits_64(right);

   TRACE("cmp trigger %s+%d right=%"PRIi64" hash=%"PRIx64,
         istr(tree_ident(s->where)), offset, right, hash);

   const jit_scalar_t args[] = {
      { .pointer = s },
      { .integer = offset },
      { .integer = right }
   };

   return new_trigger(m, CMP_TRIGGER, hash, JIT_HANDLE_INVALID, 3, args);
}

void *x_level_trigger(sig_shared_t *ss, uint32_t offset, int32_t count)
{
   rt_model_t *m = get_model();
   rt_signal_t *s = container_of(ss, rt_signal_t, shared);

   uint64_t hash = mix_bits_64(s) ^ mix_bits_32(offset) ^ mix_bits_32(count);

   TRACE("level trigger %s+%d count=%d hash=%"PRIx64,
         istr(tree_ident(s->where)), offset, count, hash);

   const jit_scalar_t args[] = {
      { .pointer = s },
      { .integer = offset },
      { .integer = count }
   };

   return new_trigger(m, LEVEL_TRIGGER, hash, JIT_HANDLE_INVALID, 3, args);
}

void x_add_trigger(void *ptr)
{
   TRACE("add trigger %p", ptr);

   rt_wakeable_t *obj = get_active_wakeable();
   assert(obj->trigger == NULL);

   obj->trigger = ptr;
}

void x_instance_name(attr_kind_t kind, unsigned hops, text_buf_t *tb)
{
   rt_model_t *m = get_model();
   rt_scope_t *s = get_active_scope(m);

   for (unsigned i = 0; i < hops; i++) {
      assert(s->parent != NULL);
      s = s->parent;
   }

   switch (kind) {
   case ATTR_INSTANCE_NAME:
      get_instance_name(s, tb);
      break;
   case ATTR_PATH_NAME:
      get_path_name(s, tb);
      break;
   default:
      should_not_reach_here();
   }
}

int32_t *x_get_counters(jit_handle_t handle)
{
   rt_model_t *m = get_model();
   ident_t name = jit_get_name(m->jit, handle);

   return cover_get_counters(m->cover, name);
}

void x_timing_check(int64_t stamp, int64_t limit, object_t *where)
{
   diag_t *d = diag_new(DIAG_ERROR, &(where->loc));

   vlog_node_t v = vlog_from_object(where);
   assert(v != NULL);
   assert(vlog_kind(v) == V_TCHECK);

   static const char *names[] = {
      [V_TCHECK_SETUP]    = "$setup",
      [V_TCHECK_HOLD]     = "$hold",
      [V_TCHECK_RECOVERY] = "$recovery",
      [V_TCHECK_REMOVAL]  = "$removal",
      [V_TCHECK_WIDTH]    = "$width",
      [V_TCHECK_PERIOD]   = "$period",
      [V_TCHECK_SKEW]     = "$skew",
   };

   rt_model_t *m = get_model();

   LOCAL_TEXT_BUF tb = tb_new();
   get_instance_name(get_active_scope(m), tb);

   char stamp_buf[32], now_buf[32], limit_buf[32];
   fmt_time_r(stamp_buf, sizeof(stamp_buf), stamp, "");
   fmt_time_r(now_buf, sizeof(now_buf), model_now(m, NULL), "");
   fmt_time_r(limit_buf, sizeof(limit_buf), limit, "");

   diag_printf(d, "timing check violation: %s(%s, %s, %s)",
               names[vlog_subkind(v)], stamp_buf, now_buf, limit_buf);
   diag_hint(d, NULL, "instance '%s'", tb_get(tb));

   emit_vhdl_diag(d, SEVERITY_ERROR);
}
