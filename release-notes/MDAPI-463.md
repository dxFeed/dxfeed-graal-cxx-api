* **\[MDAPI-463]\[C]** **\[BREAKING]** The C API (`include/dxfeed_graal_c_api/api.h`) is a library of its own,
  `dxFeedGraalCApi`, shared and static, with its own version. The C API stays preliminary
  (see [C API Design](C_API.md)).
    * **\[BREAKING]** `dxFeedGraalCxxApi` no longer exports the `dxfc_` functions: link `dxfcxx::dxfc` (the shared
      library, it exports only the `dxfc_` functions) or `dxfcxx::dxfc_static` (the static library, it links
      `dxfcxx::static`) of the CMake package, or the files `dxFeedGraalCApi` and `dxFeedGraalCApi_static`.
    * A program that uses the shared C API library and the C++ library has two independent instances: two Graal
      isolates with their own system properties and endpoints.
    * `DXFC_API_VERSION` (and `DXFC_API_VERSION_MAJOR`, `_MINOR`, `_PATCH`) is the version of the C API, `0.2.0`; the
      shared library is `libdxFeedGraalCApi.so.0.2` on Linux and `libdxFeedGraalCApi.0.2.dylib` on macOS: while the
      version is `0.y`, its minor version is a part of the name, since a minor release may change the C API.
    * **\[BREAKING]** Every function reports its failure by a code of `dxfc_error_code_t` and keeps the reason in the
      last error of the calling thread: `dxfc_get_last_error()`, `dxfc_get_last_error_message()` (the message, the
      function, the component, the class and the stack trace of a Java exception) and `dxfc_clear_last_error()`. New
      codes: `DXFC_EC_INVALID_ARGUMENT`, `DXFC_EC_ILLEGAL_STATE`, `DXFC_EC_JAVA_EXCEPTION`, `DXFC_EC_OUT_OF_MEMORY`,
      `DXFC_EC_BUFFER_TOO_SMALL` and `DXFC_EC_NOT_IMPLEMENTED`. No exception leaves a function of the C API.
    * **\[BREAKING]** A `NULL` argument, a freed handle, a handle of another type and a value out of the range of its
      enumeration return `DXFC_EC_INVALID_ARGUMENT` instead of crashing or succeeding. The handles are typed
      (`dxfc_dxendpoint_t` and others are pointers to distinct incomplete types, not `void *`).
    * **\[BREAKING]** `dxfc_system_get_property()` takes `required_size`: a value that does not fit is not cut, the
      function returns `DXFC_EC_BUFFER_TOO_SMALL` and the size it needs; `buffer` `NULL` with `buffer_size` 0 queries
      the size.
    * **\[BREAKING]** A closed endpoint returns `DXFC_EC_ILLEGAL_STATE` from `connect`, `reconnect`, `user`,
      `password` and `add_state_change_listener`; the waits return at once. The waits called inside a callback of the
      library return `DXFC_EC_ILLEGAL_STATE` instead of a deadlock. After the library has shut down at the exit of
      the process, every function returns `DXFC_EC_ILLEGAL_STATE`; the functions of the last error keep working.
    * **\[BREAKING]** `dxfc_dxendpoint_get_feed()` and `dxfc_dxendpoint_get_publisher()` return
      `DXFC_EC_NOT_IMPLEMENTED` instead of `DXFC_EC_SUCCESS` without a handle.
    * `dxfc_set_error_handler()` receives the errors that have no caller to return to (a failure in a callback, a
      failure while an object is released), the warnings and the INFO messages, as `dxfc_error_info_t`; `NULL` turns
      the delivery off.
    * The state change listeners are thread-safe, and a listener removed by
      `dxfc_dxendpoint_remove_state_change_listener()` can be added again (adding it did nothing before).
    * **\[BREAKING]** `dxfc_dxendpoint_free()` removes the listeners added through the handle, waiting for their calls
      in progress, so `user_data` may be freed after it returns; an endpoint of `dxfc_dxendpoint_create()`,
      `dxfc_dxendpoint_create2()` or `dxfc_dxendpoint_builder_build()` is closed (it stayed open before). The listeners
      are removed before the endpoint is closed, so they do not receive the `CLOSED` notification.
    * **\[BREAKING]** The functions of the header are marked `DXFC_EXPORT` instead of `DXFCPP_EXPORT`; the header no
      longer defines `DXFCPP_EXPORT`.
    * Windows: `dxFeedGraalCApi.dll` is built and installed with the static C runtime too, and is in the `-static-mt`
      archives.
