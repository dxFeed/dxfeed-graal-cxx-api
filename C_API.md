# dxFeed Graal C API Design

This document is the contract of the C API of the library: the functions with the `dxfc_` prefix declared in
[`include/dxfeed_graal_c_api/api.h`](include/dxfeed_graal_c_api/api.h). It states the rules that every function follows
and that the tests check: errors, handles, strings, callbacks, `NULL` arguments, endpoint states and process exit.

> **Preliminary.** The C API is preliminary. Its functions, types and binary interface may change in a minor release until a version of
> the C API is declared ready. The C++ API is not affected by this status.

This document describes the target contract. The scenario fuzzer of
[How the contract is checked](#how-the-contract-is-checked) is not there yet. The release notes name each change as it
lands.

- [Choosing between the two C interfaces](#choosing-between-the-two-c-interfaces)
- [Layers and libraries](#layers-and-libraries)
- [Two instances in one process](#two-instances-in-one-process)
- [Binary interface and versions](#binary-interface-and-versions)
- [Naming](#naming)
- [Errors](#errors)
- [Handles](#handles)
- [Strings](#strings)
- [Events and symbols](#events-and-symbols)
- [Callbacks](#callbacks)
- [NULL arguments](#null-arguments)
- [Endpoint states](#endpoint-states)
- [Threads](#threads)
- [Process exit](#process-exit)
- [How the contract is checked](#how-the-contract-is-checked)

## Choosing between the two C interfaces

Two C interfaces reach dxFeed through the Graal Native SDK:

| | `dxfc_` (this library) | `dxfg_v4_` (Graal Native SDK) |
|---|---|---|
| Meant for | Applications written in C, and bindings that the user writes for another language | Maintained wrappers for other languages (.NET, Swift, Go, C++, Rust) |
| Graal isolates | Hidden: no isolate or thread arguments | Every call takes an isolate thread |
| Errors | A code, plus the last error of the thread and an error handler | A status code, plus an out parameter for the exception |
| Binary interface | Versioned on its own, independent of the generations of the SDK | Follows the SDK; earlier generations are deprecated |
| Idioms | Plain C: typed handles, caller buffers, `user_data` in callbacks | Mirrors the Java classes |

Take `dxfc_` to write a C program, or a binding of your own, without managing Graal isolates and threads. It is also the
replacement for the earlier dxFeed C API (dxfeed-c-api). Take `dxfg_v4_` to build a wrapper that needs the whole Java
API surface and its own control over isolates.

## Layers and libraries

```mermaid
%%{init: {"flowchart": {"wrappingWidth": 400}}}%%
flowchart TB
    capp["C application"] --> dxfc
    cxxapp["C++ application"] --> dxfcxx
    dxfc["dxfc, shared or static<br/>exports only dxfc_*<br/>C layer and C++ core"]
    dxfcxx["dxfcxx, shared or static<br/>exports the C++ API<br/>C++ core"]
    dxfc --> sdk["DxFeedGraalNativeSdk (dxfg_)"]
    dxfcxx --> sdk
```

- `dxfc` is a separate library with its own version: `dxfcxx::dxfc` and `dxfcxx::dxfc_static` in the CMake package.
  Its shared build exports only the `dxfc_*` functions; the C++ core is linked into it from the static `dxfcxx` and
  stays hidden. Its static build holds only the C layer and links the static `dxfcxx`. On Windows the shared `dxfc` is
  shipped with the static and the dynamic C runtime, because a C interface does not pass C++ objects across the
  library boundary.
- `dxfcxx` is the C++ library. It no longer exports `dxfc_*` functions.
- Both libraries use the same Graal Native SDK library.

## Two instances in one process

A process may use both libraries, for example a C++ application with a plugin written against the C API. The shared
`dxfc` carries its own copy of the C++ core, so a process that loads it and also uses `dxfcxx` has two independent
instances:

- two Graal isolates over the one loaded Native SDK library, each with its own heap and threads;
- separate system properties: `dxfc_system_set_property` does not change what the C++ API sees, and the reverse;
- separate endpoints and connections: a C++ `DXEndpoint` and a `dxfc_dxendpoint_t` are never the same endpoint, and
  the default endpoint of one library is not the default endpoint of the other;
- separate error handling: the error handler of the C API does not receive errors of the C++ API, and the reverse;
- separate handles: a handle of one library means nothing to the other.

The isolate arguments from the `DXFCPP_ISOLATE_ARGUMENTS` environment variable apply to both isolates;
`dxfcpp::System::setIsolateArguments` applies only to the isolate of the C++ API. When the creation of one isolate
fails (for example, a wrong value of a heap option), do not use the other library: the Native SDK library does not
return from the creation of an isolate after a failed one in the same process.

The static `dxfc` has no core of its own: it links the static `dxfcxx`. An executable with both static libraries has
one core and one instance, which the C API and the C++ API share: one isolate and the same system properties. The
handles of the C API still mean nothing to the C++ API. Linking the static `dxfc` together
with the shared `dxfcxx` is not supported: the executable and the shared library would then carry the same core.

## Binary interface and versions

- `DXFC_API_VERSION` in the header and the `VERSION` and `SOVERSION` of `dxfc` are independent of the version of the
  C++ library.
- While the C API is preliminary, its version is `0.y` and a minor release may change it, so the `SOVERSION` is `0.y`
  too: `libdxFeedGraalCApi.so.0.3` on Linux, `libdxFeedGraalCApi.0.3.dylib` on macOS. From `1.0` it is the major
  version.
- A pull request that changes the interface (the declarations of the header) raises the minor or the major version
  of `DXFC_API_VERSION_*` in `api.h` (a patch release does not change the interface): the release scripts do not
  change it. CI compares the header with the latest release (`scripts/c_api_version.py`) and fails when the interface
  differs and the major and minor versions are the same.
- Once a version is declared ready, a major version only adds: new functions, new error codes, new enumerators at the
  end of an enumeration. Existing values never change.
- A structure added to the interface starts with a `size_t struct_size` member: the caller sets it to `sizeof` of the
  structure it was compiled with, so the library can add members at the end.
- Handles are pointer-sized. A typed handle has the same size and passing convention as the earlier `void *` handle.

## Naming

- Functions: `dxfc_<entity>_<verb>`, for example `dxfc_dxendpoint_connect`, `dxfc_system_get_property`. Functions of
  the whole library have no entity: `dxfc_get_last_error`, `dxfc_set_error_handler`.
- Types: `dxfc_<name>_t`. Enumerators: `DXFC_<abbreviation>_<NAME>`, for example `DXFC_EC_SUCCESS`,
  `DXFC_DXENDPOINT_STATE_CLOSED`.
- Every function returns `dxfc_error_code_t`, except `dxfc_get_last_error` (returns the stored code),
  `dxfc_clear_last_error` (returns nothing) and the helpers of the event structures, such as `dxfc_quote_init` and
  `dxfc_quote_get_time`: they are `static inline` functions of the header, not exported, and do not check their
  arguments. Results go to out parameters, which come last.
- A function that creates a handle has a pair that releases it: `..._new_builder` and `..._builder_free`,
  `..._create` and `..._free`. A borrowed handle has no pair: the feed and the publisher handles of
  `dxfc_dxendpoint_get_feed` and `dxfc_dxendpoint_get_publisher` belong to the endpoint handle and are released with it.
- Constants of a type that is stored in a structure are integers of a fixed width with named values, not enumerations,
  so that the layout does not depend on the compiler: `dxfc_event_type_t` (`DXFC_ET_*`), `dxfc_symbol_kind_t`
  (`DXFC_SK_*`).

## Errors

### Error codes

| Code | Meaning |
|---|---|
| `DXFC_EC_SUCCESS` (0) | The call succeeded. |
| `DXFC_EC_G_ERR` | An error of the Graal runtime, for example the isolate could not be created or the thread could not be attached to it. |
| `DXFC_EC_ERROR` (10000) | A failure that no other code describes. |
| `DXFC_EC_INVALID_ARGUMENT` | A `NULL` pointer that is not allowed, a value out of range, or a handle that is freed, unknown or of another type. |
| `DXFC_EC_ILLEGAL_STATE` | The call is not allowed in the current state: a closed endpoint, a blocking call inside a callback, or a call after the library shut down at process exit. |
| `DXFC_EC_JAVA_EXCEPTION` | The Java code threw an exception; its class and stack trace are in the last error. |
| `DXFC_EC_OUT_OF_MEMORY` | Memory allocation failed. |
| `DXFC_EC_BUFFER_TOO_SMALL` | The caller buffer is too small; the required size is reported. |
| `DXFC_EC_NOT_IMPLEMENTED` | The function is declared but not implemented yet. |

The new codes are added after the existing ones; the values of `DXFC_EC_SUCCESS`, `DXFC_EC_G_ERR` and `DXFC_EC_ERROR`
do not change.

### Rules of every function

Each function runs its body inside one internal barrier, in this order:

1. Check the arguments: `NULL` pointers, enumeration values, handles. A failed check returns
   `DXFC_EC_INVALID_ARGUMENT` before any work is done.
2. Do the work.
3. On success, write the out parameters and clear the last error of the thread.
4. On failure, fill the last error of the thread and return the code. Out parameters are not written, with one
   exception: the required size of a buffer, see [Caller buffers](#caller-buffers).

No exception leaves a C function. The barrier maps a C++ exception to a code in this order:

| Exception | Code |
|---|---|
| A Java exception | `DXFC_EC_JAVA_EXCEPTION` |
| A Graal error that means the isolate shut down | `DXFC_EC_ILLEGAL_STATE` |
| Any other Graal error | `DXFC_EC_G_ERR` |
| An invalid argument found by the C++ layer | `DXFC_EC_INVALID_ARGUMENT` |
| `std::bad_alloc` | `DXFC_EC_OUT_OF_MEMORY` |
| Anything else | `DXFC_EC_ERROR` |

### Last error of the thread

Each thread has its own last error. It holds the code, the function that failed, the component of the library, the
message, and for a Java exception its class and stack trace.

```c
// Returns the code of the last error of the calling thread, DXFC_EC_SUCCESS when there is none.
dxfc_error_code_t dxfc_get_last_error(void);

// Copies one text field of the last error into the caller buffer.
dxfc_error_code_t dxfc_get_last_error_message(dxfc_error_field_t field, char *buffer, size_t buffer_size,
                                              size_t *required_size);

// Clears the last error of the calling thread.
void dxfc_clear_last_error(void);
```

`dxfc_error_field_t` selects the field: `DXFC_EF_MESSAGE`, `DXFC_EF_FUNCTION`, `DXFC_EF_COMPONENT`,
`DXFC_EF_JAVA_CLASS_NAME`, `DXFC_EF_JAVA_STACK_TRACE`. A field without a value is an empty string.

Rules:

- A successful call of any other `dxfc_*` function clears the last error. After a success, `dxfc_get_last_error`
  returns `DXFC_EC_SUCCESS` and every field is empty.
- A failed call replaces the last error.
- The three functions above never change the last error, even when `dxfc_get_last_error_message` itself fails, for
  example on a small buffer.
- The message of an argument check names the function and the parameter, for example
  `dxfc_dxendpoint_connect: address is NULL`.
- The library returns no pointers into its per-thread storage: the text is copied into the caller buffer, so it has no
  lifetime to track.
- Callbacks of the library run on other threads and do not touch the last error of the thread that registered them.
  An error inside a callback goes to the [error handler](#error-handler).
- A thread that never called a failing function has an empty last error.

### Caller buffers

`dxfc_system_get_property` and `dxfc_get_last_error_message` write a string into a caller buffer:
`char *buffer, size_t buffer_size, size_t *required_size`. The required size is in bytes and includes the terminating
NUL.

| Call | Result |
|---|---|
| The buffer fits the value | `DXFC_EC_SUCCESS`; the value and the NUL are written; `*required_size` is written when not `NULL`. |
| The buffer is shorter than the value | `DXFC_EC_BUFFER_TOO_SMALL`; the buffer is not changed; `*required_size` is written when not `NULL`. |
| `buffer` is `NULL` and `buffer_size` is 0 (size query) | `DXFC_EC_SUCCESS`; `*required_size` is written. `required_size` must not be `NULL`. |
| `buffer` is `NULL` and `buffer_size` is not 0 | `DXFC_EC_INVALID_ARGUMENT`. |
| `buffer` is not `NULL` and `buffer_size` is 0 | `DXFC_EC_BUFFER_TOO_SMALL`. |

A value is never shortened. The required size written with `DXFC_EC_BUFFER_TOO_SMALL` is the one out parameter that a
failure writes.

### Error handler

Some errors have no caller to return to: an exception in a callback, a failure while the library releases an object, a
warning. They go to the error handler of the library.

```c
typedef enum dxfc_error_level_t {
    DXFC_EL_ERROR = 0,
    DXFC_EL_WARN,
    DXFC_EL_INFO,
} dxfc_error_level_t;

typedef struct dxfc_error_info_t {
    size_t struct_size;            // sizeof(dxfc_error_info_t) of the library
    dxfc_error_level_t level;
    uint64_t id;                   // from 1, increasing in the order of the reports
    int64_t time;                  // milliseconds since the UNIX epoch (UTC)
    uint64_t thread_id;            // a hash of the id of the reporting thread
    const char *component;         // for example "DXEndpoint"
    const char *location;          // source file and line of the report
    const char *message;
    const char *java_class_name;   // empty when the error is not a Java exception
    const char *java_stack_trace;  // empty when the error is not a Java exception
} dxfc_error_info_t;

typedef void (*dxfc_error_handler_t)(const dxfc_error_info_t *info, void *user_data);

dxfc_error_code_t dxfc_set_error_handler(dxfc_error_handler_t handler, void *user_data);
```

- The process has one handler for the C API. Setting a handler replaces the previous one.
- Setting `NULL` turns delivery off. Called outside callbacks of the library, it returns after every running call of
  the previous handler on other threads has finished; called inside a callback, including the handler itself, it does
  not wait. Until a handler is set, errors go to the standard error stream.
- The handler runs on the thread that reported the error, often a thread of the SDK, and may run on several threads at
  once: it must be thread-safe.
- `info` and its strings are valid only during the call; copy what you need to keep. All strings are UTF-8 and never
  `NULL`.
- The handler may call `dxfc_*` functions. An error that such a call reports to the handler is not delivered again; the
  call returns its code as usual. The handler does not change the last error of any thread.
- The struct only grows at the end; read `struct_size` before reading a member added in a later version.

## Handles

```c
typedef struct dxfc_dxendpoint_builder_s *dxfc_dxendpoint_builder_t;
typedef struct dxfc_dxendpoint_s *dxfc_dxendpoint_t;
typedef struct dxfc_dxfeed_s *dxfc_dxfeed_t;
typedef struct dxfc_dxpublisher_s *dxfc_dxpublisher_t;
typedef struct dxfc_dxfeedsubscription_s *dxfc_dxfeedsubscription_t;
```

- Each kind of handle is a distinct type: a builder handle passed where an endpoint handle is expected does not
  compile without a cast.
- The library checks every handle at run time. A handle is a type tag plus an id from one counter of the process; ids
  are not reused. A freed, unknown or foreign handle, or a handle of another type passed through a cast, returns
  `DXFC_EC_INVALID_ARGUMENT`. A double free returns `DXFC_EC_INVALID_ARGUMENT`; it does not crash.
- A handle is not a pointer to memory: never dereference it.
- `dxfc_dxendpoint_free` releases the handle. An endpoint created by `dxfc_dxendpoint_create`,
  `dxfc_dxendpoint_create2` or `dxfc_dxendpoint_builder_build` is closed when its handle is freed. The default
  endpoint returned by `dxfc_dxendpoint_get_instance` is shared by the process and stays open; each call returns a new
  handle to it with its own `user_data`, freed on its own.
- `dxfc_dxendpoint_builder_free` releases a builder; building an endpoint does not free the builder.
- `dxfc_dxendpoint_get_feed` and `dxfc_dxendpoint_get_publisher` return handles borrowed from the endpoint handle, as
  `getFeed` and `getPublisher` of Java return objects that the endpoint owns. Every call with the same endpoint handle
  returns the same feed handle and the same publisher handle; each handle of the default endpoint gets its own.
  `dxfc_dxendpoint_free` releases them together with the endpoint handle, and then they return
  `DXFC_EC_INVALID_ARGUMENT` like any freed handle.
- A subscription handle comes from `dxfc_dxfeed_create_subscription` or `dxfc_dxfeedsubscription_create` and is
  released by `dxfc_dxfeedsubscription_free`. A subscription does not belong to an endpoint, as in Java: it stays valid
  after `dxfc_dxendpoint_free` of the endpoints it is attached to, and is freed by its own call.
- Handles are not shared between the C API and the C++ API, see
  [Two instances in one process](#two-instances-in-one-process).

## Strings

- Every string is UTF-8 and NUL-terminated. An argument string that is not valid UTF-8 is rejected with
  `DXFC_EC_INVALID_ARGUMENT` before it reaches the Java code.
- The library copies every argument string before the function returns; the caller may free it at once.
- The library never returns a pointer to a string it owns, except in `dxfc_error_info_t` during a call of the error
  handler. Strings are returned by copying into caller buffers, see [Caller buffers](#caller-buffers).
- An empty string is a valid argument; whether it is a valid value is decided by the function (an empty property key,
  for example, fails in the Java code). The exception is the symbol of a published event: an empty one is rejected
  with `DXFC_EC_INVALID_ARGUMENT`.

## Events and symbols

```c
typedef struct dxfc_event_t {
    size_t struct_size;            /* sizeof of the whole event structure */
    dxfc_event_type_t event_type;  /* DXFC_ET_QUOTE, ... */
    const char *event_symbol;
    int64_t event_time;
} dxfc_event_t;

typedef struct dxfc_quote_t {
    dxfc_event_t event;            /* the common header comes first */
    int32_t time_millis_sequence;
    /* ... the other stored fields of Quote */
} dxfc_quote_t;
```

- An event is a plain C structure of its type with the common header `dxfc_event_t` as its first member. A pointer to
  the structure converts to a pointer to the header and back. The members follow the stored fields of the Java event;
  the values that Java derives from them are read with the helpers of the header (`dxfc_quote_get_sequence`,
  `dxfc_quote_get_time`, `dxfc_quote_get_time_nanos`), which match the C++ and Java getters.
- Initialize an event with its helper (`dxfc_quote_init`): it sets `struct_size` and the type, and the defaults of
  Java, NaN in the prices and the sizes. A zeroed structure has neither and is rejected.
- The header never grows. The structure of a type grows only at the end, and `struct_size` is its `sizeof` in the
  version the caller was compiled with:

  | Direction | The caller's structure is smaller | Larger | Smaller than the first version |
  |---|---|---|---|
  | Input (publishing) | the missing members get their defaults | `DXFC_EC_INVALID_ARGUMENT` | `DXFC_EC_INVALID_ARGUMENT` |
  | In-out (last event) | only its own members are written | the members of the library are written, the rest is not changed | `DXFC_EC_INVALID_ARGUMENT` |

  An event passed to a listener is a structure of the library: its `struct_size` is the `sizeof` in the version of the
  library, which may be newer than the header of the caller. The members the caller knows are there; a caller that
  reads a member of a newer version checks `struct_size` first.

- Arrays of events and of symbols are arrays of pointers, `const dxfc_event_t *const *` and
  `const dxfc_symbol_t *const *`, with a count: an array of structures could neither grow nor mix types.
- A function that takes an array checks every element before it does anything; the message of an invalid element
  names its index, for example `events[1].event_symbol: invalid UTF-8 at byte 1`. The checks: not `NULL`, a known
  type, a valid `struct_size`, and for an event a non-empty UTF-8 symbol.
- An unknown value of `dxfc_event_type_t` or `dxfc_symbol_kind_t` returns `DXFC_EC_INVALID_ARGUMENT`. This version
  has one type of event, `DXFC_ET_QUOTE`.
- `dxfc_symbol_t` is tagged by `kind`: `DXFC_SK_STRING` with a UTF-8 `string`, or `DXFC_SK_WILDCARD`, which needs the
  endpoint property `dxfeed.wildcard.enable=true` (without it, Java accepts the wildcard and delivers nothing).
- `dxfc_dxpublisher_publish_events` copies the events before it returns. Events without subscribers are dropped, as
  in Java.
- `dxfc_dxfeedsubscription_add_symbols` and `dxfc_dxfeedsubscription_remove_symbols` copy the symbols before they
  return.

### Last events

`dxfc_dxfeed_get_last_event` and `dxfc_dxfeed_get_last_event_if_subscribed` fill an event that the caller prepared
(`dxfc_quote_init`, then the symbol) with the last value of its type and symbol, as `DXFeed.getLastEvent` in Java.

- Only lasting events have last values: in this version, Quote. Another type returns `DXFC_EC_INVALID_ARGUMENT`.
- The feed keeps last events only for the symbols of its subscriptions. With such a subscription, the event gets the
  last value, or the defaults (NaN prices and sizes) when no event has come yet, and the flag of
  `dxfc_dxfeed_get_last_event_if_subscribed` is `1`. Without one, the event is not changed and the flag is `0`; this
  is not an error. A wildcard subscription does not count.
- The feeds of `STREAM_FEED` and `STREAM_PUBLISHER` endpoints and the feed of a closed endpoint have no last events.
  The feed of a `PUBLISHER` endpoint keeps the events published to it.
- `struct_size` and the pointer `event_symbol` of the caller stay; the event gets no string of the library.

## Callbacks

### State change listeners

```c
typedef void (*dxfc_dxendpoint_state_change_listener)(dxfc_dxendpoint_state_t old_state,
                                                      dxfc_dxendpoint_state_t new_state, void *user_data);
```

- `user_data` is the value given when the endpoint was created; the library never reads it.
- A listener runs on a thread of the SDK, never on the thread that added it.
- Adding, removing and calling listeners are thread-safe.
- Adding a listener that is already registered does nothing: it is called once per change. Removing a listener that
  is not registered returns `DXFC_EC_SUCCESS`. A listener removed and added again is registered again.
- Called outside callbacks of the library, `dxfc_dxendpoint_remove_state_change_listener` returns after the running
  calls of that listener on other threads have finished, also when another thread removes the same listener at the same
  time. Called inside any callback of the library, it does not wait, so two listeners that remove each other on two
  threads cannot block each other forever: no new call of the listener starts, but a call already in progress on
  another thread may still run.
- A listener may call `dxfc_*` functions, except the blocking ones: `dxfc_dxendpoint_await_processed`,
  `dxfc_dxendpoint_await_not_connected` and `dxfc_dxendpoint_close_and_await_termination` return
  `DXFC_EC_ILLEGAL_STATE` inside any callback of the library instead of waiting forever.

### Freeing an endpoint with live listeners

`dxfc_dxendpoint_free` follows this protocol:

1. Mark the handle freed: new calls with it return `DXFC_EC_INVALID_ARGUMENT`, and no new call of the listeners added
   through it starts.
2. Remove the listeners added through the handle, waiting for their calls that run on other threads.
3. Release the handle. If it was the handle of an endpoint created by `dxfc_dxendpoint_create`,
   `dxfc_dxendpoint_create2` or `dxfc_dxendpoint_builder_build`, the endpoint is closed.

Listeners and `user_data` belong to the handle. Each handle of the default endpoint has its own `user_data` and its own
listeners, and freeing one of them does not touch the others or close the endpoint.

Called outside callbacks of the library, `dxfc_dxendpoint_free` returns when no listener added through the handle runs
on another thread, and none will be called again. After that, `user_data` may be freed.

Called inside any callback of the library, including a listener of the same handle, `dxfc_dxendpoint_free` cannot wait.
No new call of the listeners starts after it returns, but the listener that called it runs to its end, and a call
already in progress on another thread may still run. The handle is released when those calls have returned. To free
`user_data` right after `free`, call `free` outside callbacks.

`free` removes the listeners before the endpoint is closed, so they do not receive the `CLOSED` notification. To see
it, call `dxfc_dxendpoint_close` first and free the handle after the notification.

### Event listeners

```c
typedef void (*dxfc_dxfeedsubscription_event_listener)(dxfc_dxfeedsubscription_t subscription,
                                                       const dxfc_event_t *const *events, size_t size,
                                                       void *user_data);
```

- A call gets the events of one notification, at least one. The array, the events and their strings belong to the
  library and are valid only until the listener returns. Events of a type that the C API has no structure for are not
  passed.
- A listener runs on a thread of the SDK. The calls for one subscription do not overlap: its listeners are called one
  after another for each notification, and the next notification waits for them.
- A listener is the pair of the function and `user_data`: the same function with another `user_data` is another
  listener. Adding a pair that is already registered does nothing; removing a pair that is not registered returns
  `DXFC_EC_SUCCESS`. A listener added during a notification gets the next one.
- Called outside callbacks of the library, `dxfc_dxfeedsubscription_remove_event_listener` returns after the running
  calls of that listener have finished, also when another thread removes the same pair at the same time. Called inside
  any callback, it does not wait, as for the state change listeners.
- Adding a listener to a closed subscription returns `DXFC_EC_ILLEGAL_STATE`: it would never be called.
- `dxfc_dxfeedsubscription_free` removes the listeners and closes the subscription. Called outside callbacks, it returns
  when no listener of the subscription runs, and none will be called again; then `user_data` may be freed. Called
  inside a callback, including a listener of the same subscription, it does not wait: the listener that called it runs
  to its end, and a call in progress on another thread may still run. The handle is invalid after `free`, even when it
  fails.
- A listener may call `dxfc_*` functions, except the blocking ones, which return `DXFC_EC_ILLEGAL_STATE` inside any
  callback of the library.

## NULL arguments

Every pointer argument is checked. A `NULL` where the table does not allow it returns `DXFC_EC_INVALID_ARGUMENT`.
A `NULL` handle is always invalid. A value of an enumeration out of its range returns `DXFC_EC_INVALID_ARGUMENT`.

| Function | May be `NULL` | Must not be `NULL` |
|---|---|---|
| `dxfc_system_set_property` | | `key`, `value` |
| `dxfc_system_get_property` | `buffer` (only with `buffer_size` 0), `required_size` (except in a size query) | `key` |
| `dxfc_dxendpoint_new_builder` | | `builder` (out) |
| `dxfc_dxendpoint_builder_with_role` | | `builder` |
| `dxfc_dxendpoint_builder_with_name` | | `builderHandle`, `name` |
| `dxfc_dxendpoint_builder_with_property` | | `builder`, `key`, `value` |
| `dxfc_dxendpoint_builder_with_properties` | `properties` (only with `size` 0) | `builder`; each `properties[i]` and its `key` and `value` |
| `dxfc_dxendpoint_builder_supports_property` | | `builder`, `key`, `supports` (out) |
| `dxfc_dxendpoint_builder_build` | `user_data` | `builder`, `endpoint` (out) |
| `dxfc_dxendpoint_builder_free` | | `builder` |
| `dxfc_dxendpoint_get_instance` | `user_data` | `endpoint` (out) |
| `dxfc_dxendpoint_get_instance2` | `user_data` | `endpoint` (out) |
| `dxfc_dxendpoint_create` | `user_data` | `endpoint` (out) |
| `dxfc_dxendpoint_create2` | `user_data` | `endpoint` (out) |
| `dxfc_dxendpoint_close` | | `endpoint` |
| `dxfc_dxendpoint_close_and_await_termination` | | `endpoint` |
| `dxfc_dxendpoint_get_role` | | `endpoint`, `role` (out) |
| `dxfc_dxendpoint_user` | | `endpoint`, `user` |
| `dxfc_dxendpoint_password` | | `endpoint`, `password` |
| `dxfc_dxendpoint_connect` | | `endpoint`, `address` |
| `dxfc_dxendpoint_reconnect` | | `endpoint` |
| `dxfc_dxendpoint_disconnect` | | `endpoint` |
| `dxfc_dxendpoint_disconnect_and_clear` | | `endpoint` |
| `dxfc_dxendpoint_await_processed` | | `endpoint` |
| `dxfc_dxendpoint_await_not_connected` | | `endpoint` |
| `dxfc_dxendpoint_get_state` | | `endpoint`, `state` (out) |
| `dxfc_dxendpoint_add_state_change_listener` | | `endpoint`, `listener` |
| `dxfc_dxendpoint_remove_state_change_listener` | | `endpoint`, `listener` |
| `dxfc_dxendpoint_get_feed` | | `endpoint`, `feed` (out) |
| `dxfc_dxendpoint_get_publisher` | | `endpoint`, `publisher` (out) |
| `dxfc_dxendpoint_free` | | `endpoint` |
| `dxfc_dxpublisher_publish_events` | `events` (only with `size` 0) | `publisher`; each `events[i]` and its `event_symbol` |
| `dxfc_dxfeed_create_subscription` | | `feed`, `event_types`, `subscription` (out) |
| `dxfc_dxfeed_attach_subscription` | | `feed`, `subscription` |
| `dxfc_dxfeed_detach_subscription` | | `feed`, `subscription` |
| `dxfc_dxfeed_get_last_event` | | `feed`, `event` and its `event_symbol` |
| `dxfc_dxfeed_get_last_event_if_subscribed` | | `feed`, `event` and its `event_symbol`, `subscribed` (out) |
| `dxfc_dxfeedsubscription_create` | | `event_types`, `subscription` (out) |
| `dxfc_dxfeedsubscription_add_symbols` | `symbols` (only with `size` 0) | `subscription`; each `symbols[i]` and its `string` (`DXFC_SK_STRING`) |
| `dxfc_dxfeedsubscription_remove_symbols` | `symbols` (only with `size` 0) | `subscription`; each `symbols[i]` and its `string` (`DXFC_SK_STRING`) |
| `dxfc_dxfeedsubscription_add_event_listener` | `user_data` | `subscription`, `listener` |
| `dxfc_dxfeedsubscription_remove_event_listener` | `user_data` | `subscription`, `listener` |
| `dxfc_dxfeedsubscription_close` | | `subscription` |
| `dxfc_dxfeedsubscription_free` | | `subscription` |
| `dxfc_get_last_error` | (no parameters) | |
| `dxfc_get_last_error_message` | `buffer` (only with `buffer_size` 0), `required_size` (except in a size query) | |
| `dxfc_clear_last_error` | (no parameters) | |
| `dxfc_set_error_handler` | `handler` (turns delivery off), `user_data` | |

`dxfc_system_get_property` gains the `required_size` parameter. A property that is not set reads as an empty string.

`event_types` of `dxfc_dxfeed_create_subscription` and `dxfc_dxfeedsubscription_create` holds at least one type: an
empty list returns `DXFC_EC_INVALID_ARGUMENT`.

`dxfc_dxendpoint_builder_with_properties` checks every pair for `NULL` before it sets any. A pair that is rejected
later (for example, a key that is not valid UTF-8) fails the call, and the pairs before it stay set.

## Endpoint states

The rows are the functions that take an endpoint, a feed or a publisher handle, by the state of the endpoint. "Open" is
any of `NOT_CONNECTED`, `CONNECTING` and `CONNECTED`; "Closed" is `CLOSED`. A freed handle returns
`DXFC_EC_INVALID_ARGUMENT` from every function; after the library shut down at process exit, every function returns
`DXFC_EC_ILLEGAL_STATE`.

| Function | Open | Closed | Inside a callback of the library |
|---|---|---|---|
| `close` | `SUCCESS`, becomes `CLOSED` | `SUCCESS` | as in the state |
| `close_and_await_termination` | `SUCCESS`, becomes `CLOSED` | `SUCCESS` | `ILLEGAL_STATE` |
| `get_role`, `get_state` | `SUCCESS` | `SUCCESS` (state `CLOSED`) | as in the state |
| `user`, `password` | `SUCCESS` | `ILLEGAL_STATE` | as in the state |
| `connect`, `reconnect` | `SUCCESS` | `ILLEGAL_STATE` | as in the state |
| `disconnect`, `disconnect_and_clear` | `SUCCESS`, becomes `NOT_CONNECTED` | `SUCCESS` | as in the state |
| `await_processed`, `await_not_connected` | waits, then `SUCCESS` | `SUCCESS` at once | `ILLEGAL_STATE` |
| `add_state_change_listener` | `SUCCESS` | `ILLEGAL_STATE` | as in the state |
| `remove_state_change_listener` | `SUCCESS` | `SUCCESS` | `SUCCESS`, does not wait |
| `get_feed`, `get_publisher` | `SUCCESS` | `SUCCESS`, the same handle | as in the state |
| `free` | `SUCCESS` | `SUCCESS` | `SUCCESS`, does not wait, see [Freeing an endpoint](#freeing-an-endpoint-with-live-listeners) |
| `dxfc_dxpublisher_publish_events` | `SUCCESS` | `ILLEGAL_STATE` | as in the state |
| `dxfc_dxfeed_create_subscription`, `dxfc_dxfeed_attach_subscription` | `SUCCESS` | `ILLEGAL_STATE` | as in the state |
| `dxfc_dxfeed_detach_subscription` | `SUCCESS` | `SUCCESS` | as in the state |
| `dxfc_dxfeed_get_last_event`, `dxfc_dxfeed_get_last_event_if_subscribed` | `SUCCESS` | `SUCCESS`, the event is not changed, the flag is `0` | as in the state |

`get_feed` and `get_publisher` work with every role of the endpoint, as in Java. Java drops the events published
through a closed endpoint silently; the C API returns `DXFC_EC_ILLEGAL_STATE` instead, and so do creating and
attaching a subscription through the feed of a closed endpoint. An endpoint closed by another thread during the call
may still drop the events or the subscription with `DXFC_EC_SUCCESS`. Closing an endpoint does not close the
subscriptions attached to it: they stay usable and may be attached to another feed. `connect` reports an address of a
web service (`http://`, `https://`, `ws://`, `wss://`) as `DXFC_EC_INVALID_ARGUMENT` and an address that the Java code
rejects as `DXFC_EC_JAVA_EXCEPTION`.

A subscription is open until `dxfc_dxfeedsubscription_close` or `dxfc_dxfeedsubscription_free`. A closed subscription
is detached from its feeds and delivers no events:

| Function | Open subscription | Closed subscription |
|---|---|---|
| `dxfc_dxfeed_attach_subscription` | `SUCCESS` | `ILLEGAL_STATE` |
| `dxfc_dxfeed_detach_subscription` | `SUCCESS` | `SUCCESS` |
| `add_symbols` | `SUCCESS` | `ILLEGAL_STATE` |
| `remove_symbols` | `SUCCESS` | `SUCCESS` |
| `add_event_listener` | `SUCCESS` | `ILLEGAL_STATE` |
| `remove_event_listener`, `close` | `SUCCESS` | `SUCCESS` |

Java ignores the symbols added to a closed subscription silently; the C API reports them, and an attachment that
would deliver nothing, as `DXFC_EC_ILLEGAL_STATE`.

## Threads

- Every function may be called from any thread. The library attaches the thread to its Graal isolate on the first
  call; the caller does not manage isolate threads.
- A handle of an endpoint, a feed, a publisher or a subscription may be used from several threads at once. A builder,
  like the builders of the C++ and Java APIs, is used by one thread at a time.
- A call that races with `free` of the same handle either completes normally or returns `DXFC_EC_INVALID_ARGUMENT`; it
  never touches released memory.
- The last error is per thread, the error handler is per process, the state change listeners belong to the handle
  they were added through, and the event listeners to their subscription.

## Process exit

- The C API does not require freeing handles before exit.
- At exit, the library closes its endpoints, waits a bounded time for callbacks that are still running, and then shuts
  down the isolate. The registries of handles, listeners and the error handler are never destroyed, so a callback that
  runs during exit finds them alive.
- After the isolate has shut down, every `dxfc_*` function returns `DXFC_EC_ILLEGAL_STATE`, including calls from
  handlers registered with `atexit`. The functions of the last error keep working, so the caller can read the reason.
- Calling `dxfc_*` functions from `DllMain`, or from the destructor of a static object of a shared library while that
  library is unloaded, is not supported.

## How the contract is checked

- A test program in C11, built under AddressSanitizer and UndefinedBehaviorSanitizer, calls every function with every
  `NULL` argument that the [NULL arguments](#null-arguments) table forbids, checks the code and the last error, and
  checks that a success clears it.
- Two threads get different errors at the same time and each reads its own, under ThreadSanitizer.
- The listener and `free` rules are tested from several threads under ThreadSanitizer, the event listeners with
  events published on several threads at once.
- A quote published through a `LOCAL_HUB` endpoint reaches the listeners of a subscription with every member intact.
- Separate processes end with live handles: an endpoint that keeps reconnecting, and a subscription whose listener has
  received events.
- A scenario fuzzer runs random sequences of `dxfc_*` calls with random and `NULL` arguments (strings up to 16 KB,
  events and symbols with wrong sizes, types and strings) on a pool of live, freed and foreign handles of endpoints,
  feeds, publishers and subscriptions, in one process with one isolate, on a `LOCAL_HUB` endpoint without network.
  Its invariants: the process stays alive, a failure leaves a non-empty last error, a success leaves it empty, the
  tables of states hold, and no listener runs after its handle is freed.
- The shared `dxfc` is checked on every platform to export only `dxfc_*` symbols.
