* **\[MDAPI-57]\[C]** The C API publishes events: `dxfc_dxendpoint_get_publisher()` returns a publisher handle, and
  `dxfc_dxpublisher_publish_events()` publishes an array of events. The C API version is 0.3.0.
    * Events are plain C structures with the common header `dxfc_event_t` and a `struct_size` that lets them grow. The
      first type is Quote (`dxfc_quote_t`), with the helpers `dxfc_quote_init()`, `dxfc_quote_get_sequence()`,
      `dxfc_quote_get_time()` and `dxfc_quote_get_time_nanos()`.
    * `dxfc_symbol_t` describes a string symbol or the wildcard for the subscriptions to come.
    * The publisher handle is borrowed from the endpoint handle and released by `dxfc_dxendpoint_free()`.
    * All events are checked before any is published; an invalid one fails the call and its index is in the message.
      A closed endpoint returns `DXFC_EC_ILLEGAL_STATE` instead of dropping the events silently.
    * The description of `dxfc_dxendpoint_await_not_connected()` names `dxfc_dxendpoint_close_and_await_termination()`.
