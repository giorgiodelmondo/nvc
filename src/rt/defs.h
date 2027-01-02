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

#ifndef _RT_DEFS_H
#define _RT_DEFS_H

#include "prim.h"

#include <stdint.h>

#define RT_ALIGN_MASK    0x7
#define RT_MULTITHREADED 0

#define TIME_HIGH INT64_MAX  // Value of TIME'HIGH

#if RT_MULTITHREADED
#define RT_LOCK(x) SCOPED_LOCK(x)
#define MULTITHREADED_ONLY(x) x
#else
#define RT_LOCK(x)
#define MULTITHREADED_ONLY(x)
#endif

typedef void (*sig_event_fn_t)(uint64_t now, rt_signal_t *signal,
                               rt_watch_t *watch, void *user);
typedef void (*rt_event_fn_t)(rt_model_t *m, void *user);

typedef enum {
   R_MEMO      = (1 << 0),
   R_IDENT     = (1 << 1),
   R_COMPOSITE = (1 << 2),
} res_flags_t;

#define NET_F_FORCED       (1 << 0)   // Or has a procedural assign
#define NET_F_INOUT        (1 << 1)
#define NET_F_CACHE_EVENT  (1 << 2)
#define NET_F_R_IDENT      (1 << 3)
#define NET_F_PENDING      (1 << 4)
#define NET_F_HAS_INITIAL  (1 << 5)
#define NET_F_FAST_DRIVER  (1 << 6)
#define NET_F_EFFECTIVE    (1 << 7)
#define NET_F_SHARED       0xff       // May be copied from the signal flags
#define NET_F_NONBLOCK     (1 << 8)
#define NET_F_SKIPPED      (1 << 9)
#define NET_F_SWITCH       (1 << 10)
#define NET_F_SAMPLED      (1 << 11)  // Used in a concurrent assertion

// Special values for the delay when transferring a signal
#define TRANSFER_COPY      -1    // Change the driver immediately
#define TRANSFER_SWITCH    -2    // Set state of a bidirectional switch
#define TRANSFER_INPUT     -3    // To an input port with an SDF delay
#define TRANSFER_OUTPUT    -4    // From an output port with an SDF delay

typedef enum {
   SWITCH_OPEN,
   SWITCH_CLOSED,
   SWITCH_UNKNOWN,
} switch_state_t;
typedef uint16_t net_flags_t;

// Unused                  (1 << 8)
#define SIG_F_STD_LOGIC    (1 << 9)
#define SIG_F_CACHE_EVENT  (1 << 10)
#define SIG_F_EVENT_FLAG   (1 << 11)
#define SIG_F_REGISTER     (1 << 12)
#define SIG_F_HIDDEN       (1 << 13)  // Not the value of the declaration
#define SIG_F_SLOW_DEPOSIT (1 << 16)  // Deposit of same value has effect
typedef uint32_t sig_flags_t;

typedef enum {
   RELEASE_RECOMPUTE,
   RELEASE_RETAIN,
   RELEASE_DEASSIGN,      // Ends a procedural assign but not a force
} release_mode_t;

// Added to the number of a statement that forces a signal
#define FORCE_SITE_ASSIGN (1 << 26)

typedef enum {
   FORK_JOIN,       // Wait until the last processes started have finished
   FORK_EXIT,       // The active process has reached its end
   FORK_WAIT,       // True if there are child processes to wait for
   FORK_MARK,       // Identifies the processes started from now on
   FORK_DISABLE,    // Terminate the processes started since a mark
   FORK_LEAVE,      // Terminate the fork which contains the active process
   FORK_STATUS,     // Why the active process was resumed after a join
   FORK_REPORT,     // The last process is the report of an assertion
   FORK_END,        // An initial procedure has reached its end
   FORK_KILL,       // Terminate the program which contains the process
   FORK_BLOCK,      // The last processes execute the block with this number
   FORK_STOP,       // Terminate the processes which execute a block
} fork_op_t;

// Set in the number of a block which is not part of a module
#define DISABLE_GLOBAL (1 << 30)

typedef enum {
   QUEUE_NEW = 0x40,      // Create a semaphore or mailbox
   QUEUE_ADD,             // Append to the message being built
   QUEUE_PUT,
   QUEUE_GET,
   QUEUE_PEEK,
   QUEUE_WORD,            // Part of the message which was received
   QUEUE_RESUME,          // Receive the message the process waited for
   QUEUE_NUM,
   QUEUE_GET_KEYS,
   QUEUE_PUT_KEYS,
   OBJECT_WAIT,           // Suspend until another process has run
   OBJECT_RESUME,
   OBJECT_STAMP,          // New value of a named event in an object
   OBJECT_TRIGGERED,
   PROCESS_SELF,          // Number of the active process
   PROCESS_STATUS,
   PROCESS_KILL,          // True if the active process can continue
   PROCESS_AWAIT,         // True if the process has finished
} queue_op_t;

typedef enum {
   UNIQUE_NO_MATCH = 0x80,   // Violation of a unique or priority qualifier
   UNIQUE_OVERLAP,           // More than one match for unique or unique0
} unique_op_t;

typedef enum {
   ARRAY_NEW = 0xc0,      // Create a dynamic array or queue
   ARRAY_FILL,            // Set the elements to the default value
   ARRAY_SHARE,           // Copy the value
   ARRAY_SHARE_VALUE,     // Copy arrays which are part of a vector
   ARRAY_OWN,             // Make sure an element can be changed
   ARRAY_ASSIGN,          // Replace the value of the variable
   ARRAY_PUSH,
   ARRAY_POP,
   ARRAY_INSERT,
   ARRAY_REMOVE,
   ARRAY_TRIM,            // Limit the size of a bounded queue
   ARRAY_SLICE,
   ARRAY_APPEND,
   ARRAY_COPY,
   ARRAY_CHECK,           // Error if the array does not have this size
   ARRAY_PIN,             // Start or end of a reference to an element
   ARRAY_ORDER,           // Positions of the elements in some order
   ARRAY_PICK,            // Array with the elements in some positions
   ARRAY_FORMAT,          // String for the %p format specifier
   ARRAY_WATCH,           // Trigger an event after each change
   ARRAY_BOUNDS,          // Bounds of the array of fixed size it was made of
   ASSOC_NEW,             // Create an associative array
   ASSOC_DEFAULT,         // Value of new or of missing elements
   ASSOC_FIND,            // Address of an element or zero
   ASSOC_OWN,             // Make sure an element exists and can be changed
   ASSOC_OWNED,           // Address of the element after ASSOC_OWN
   ASSOC_EXISTS,
   ASSOC_REMOVE,
   ASSOC_CLEAR,
   ASSOC_STEP,            // Find the first, last, next or previous key
   ASSOC_KEYS,            // Queue with all the keys in order
   ASSOC_VALUES,          // Queue with the elements in the same order
   ASSOC_SAME_KEYS,
} array_op_t;

typedef enum {
   ARRAY_REVERSE,
   ARRAY_SHUFFLE,
   ARRAY_MIN,
   ARRAY_MAX,
   ARRAY_SORT,
   ARRAY_RSORT,
   ARRAY_UNIQUE,
} array_order_t;

typedef enum {
   ARRAY_KEY_UNSIGNED,
   ARRAY_KEY_SIGNED,
   ARRAY_KEY_REAL,
   ARRAY_KEY_STRING,
   ARRAY_KEY_WIDE,        // More than one word
   ARRAY_KEY_WILDCARD,
} array_key_t;

// Layout of an element: the number of scalars and some flags
#define ARRAY_FOUR_STATE 0x1    // Two words for each scalar
#define ARRAY_HANDLES    0x2    // Each scalar is a dynamic array
#define ARRAY_EMBEDDED   0x4    // Table has the arrays inside a vector
#define ARRAY_LAYOUT(count, flags) (((int64_t)(count) << 8) | (flags))
#define ARRAY_SCALARS(layout)      ((layout) >> 8)

#define ARRAY_ORDER_FLAGS(order, kind, width) \
   (((int64_t)(width) << 16) | ((kind) << 8) | (order))
#define ARRAY_KEY_ORDER(flags) ((flags) & 0xff)
#define ARRAY_KEY_KIND(flags)  (((flags) >> 8) & 0xff)
#define ARRAY_KEY_WIDTH(flags) ((flags) >> 16)

#define ARRAY_UNKNOWN INT64_MIN    // Index with unknown bits

// Type of the keys of an associative array and some flags
#define ASSOC_UNKNOWN  0x100    // Key has unknown bits
#define ASSOC_QUIET    0x200    // No warning if there is no element
#define ASSOC_POINTER  0x400    // Address of a four-state vector
#define ASSOC_NO_ALLOC 0x800    // Do not create a new element
#define ASSOC_DIR_SHIFT 12
#define ASSOC_KEY(kind, width) (((int64_t)(width) << 16) | (kind))
#define ASSOC_KEY_KIND(flags)  ((flags) & 0xff)
#define ASSOC_KEY_DIR(flags)   (((flags) >> ASSOC_DIR_SHIFT) & 0xf)
#define ASSOC_KEY_WIDTH(flags) ((flags) >> 16)

// Operations on concurrent assertions, see 1800-2023 section 16.  These
// use the string_op exit and come after the constants of array_op_t.
typedef enum {
   SVA_NEW = 0x200,       // Start to build a property
   SVA_RANGE,             // Bounds of the next node
   SVA_PUSH,              // Add a node in postfix order
   SVA_FINISH,            // True if the property can be checked
   SVA_WATCH,             // Keep the sampled value of a signal
   SVA_SAMPLE,            // Address of the sampled value
   SVA_VALUES,            // Set the values of SVA_WORD_BITS expressions
   SVA_STEP,              // Next tick, true if the process must wait
   SVA_WAIT,              // End of this wait, true if there are actions
   SVA_NEXT,              // Statement of the action block to execute
   SVA_DISABLE,           // Set the value of the disable condition
   SVA_NOW,               // Current simulation time
   SVA_CONTROL,           // Assertion control system tasks
} sva_op_t;

typedef enum {
   SVA_BOOL,              // Expression, the first bound is its number
   SVA_DELAY,             // Sequences with ## between them
   SVA_START_DELAY,       // Sequence after ## at the start
   SVA_REPEAT,
   SVA_SEQ_AND,
   SVA_SEQ_OR,
   SVA_SEQUENCE,          // Sequence used as a property
   SVA_NOT,
   SVA_AND,
   SVA_OR,
   SVA_OVERLAP,           // Operator |->
   SVA_NEXT_TICK,         // Operator |=>
} sva_node_t;

typedef enum {
   SVA_ASSERT,
   SVA_ASSUME,
   SVA_COVER,
} sva_kind_t;

typedef enum {
   SVA_NONE,
   SVA_PASS,
   SVA_FAIL,
} sva_action_t;

#define SVA_HAS_PASS 0x10     // Has a statement for this result
#define SVA_HAS_FAIL 0x20
#define SVA_KIND(flags) ((flags) & 0xf)

typedef enum {
   SVA_CONTROL_ON,
   SVA_CONTROL_OFF,
   SVA_CONTROL_KILL,
   SVA_CONTROL_PASS_ON,
   SVA_CONTROL_PASS_OFF,
   SVA_CONTROL_FAIL_ON,
   SVA_CONTROL_FAIL_OFF,
} sva_control_t;

#define SVA_UNBOUNDED (-1)
#define SVA_WORD_BITS 32      // Expressions in each word of values

typedef enum {
   VSTRING_ADD_BITS,      // Append characters to the string being built
   VSTRING_ADD_STRING,    // Append copies of another string
   VSTRING_FINISH,        // Returns the string that was built
   VSTRING_GET_BITS,      // Eight characters starting from the last
   VSTRING_COMPARE,
   VSTRING_ICOMPARE,
   VSTRING_LEN,
   VSTRING_GETC,
   VSTRING_PUTC,
   VSTRING_SUBSTR,
   VSTRING_UPPER,
   VSTRING_LOWER,
   VSTRING_PARSE_INT,
   VSTRING_PARSE_REAL,
   VSTRING_FORMAT_INT,
   VSTRING_FORMAT_REAL,
   VSTRING_SHORTREAL,     // Round a real number to single precision
   VSTRING_CHECK_SIZE,    // Error if the size of a dynamic array is negative
   VSTRING_REAL_TO_BITS,  // Real number in an array or structure
   VSTRING_BITS_TO_REAL,
   VSTRING_ADD_WORD,      // Next 64 bits of an integer, starts at the left
   VSTRING_WORDS_TO_REAL, // Real number with the value of that integer
   VSTRING_REAL_TO_WORD,  // Part of a real number converted to an integer
} vstring_op_t;

typedef enum {
   SCOPE_ROOT,
   SCOPE_INSTANCE,
   SCOPE_PACKAGE,
   SCOPE_ARRAY,
   SCOPE_RECORD,
} rt_scope_kind_t;

typedef uint16_t delta_cycle_t;
#define DELTA_CYCLE_MAX UINT16_MAX

#endif  // _RT_DEFS_H
