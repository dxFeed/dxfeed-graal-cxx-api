* **\[MDAPI-57]\[C]** The C API publishes and receives events: `dxfc_dxendpoint_get_publisher()` returns a publisher
  handle, and `dxfc_dxpublisher_publish_events()` publishes an array of events; `dxfc_dxendpoint_get_feed()` returns a
  feed handle that creates subscriptions, and their listeners receive the events. The C API version is 0.3.0.
    * Events are plain C structures with the common header `dxfc_event_t` and a `struct_size` that lets them grow. The
      first type is Quote (`dxfc_quote_t`), with the helpers `dxfc_quote_init()`, `dxfc_quote_get_sequence()`,
      `dxfc_quote_get_time()` and `dxfc_quote_get_time_nanos()`.
    * `dxfc_symbol_t` describes a string symbol or the wildcard.
    * The feed and the publisher handles are borrowed from the endpoint handle and released by `dxfc_dxendpoint_free()`.
    * All events are checked before any is published; an invalid one fails the call and its index is in the message.
      A closed endpoint returns `DXFC_EC_ILLEGAL_STATE` instead of dropping the events silently.
    * Subscriptions: `dxfc_dxfeed_create_subscription()`, `dxfc_dxfeedsubscription_create()`,
      `dxfc_dxfeed_attach_subscription()`, `dxfc_dxfeed_detach_subscription()`, `dxfc_dxfeedsubscription_add_symbols()`,
      `dxfc_dxfeedsubscription_remove_symbols()`, `dxfc_dxfeedsubscription_close()` and
      `dxfc_dxfeedsubscription_free()`. A subscription outlives the endpoints it is attached to and is freed by its own
      call; adding symbols or a listener to a closed subscription returns `DXFC_EC_ILLEGAL_STATE`.
    * Event listeners (`dxfc_dxfeedsubscription_add_event_listener()`,
      `dxfc_dxfeedsubscription_remove_event_listener()`) get the events of a notification as an array of pointers
      valid during the call. A listener is the pair of the function and `user_data`; removing it and freeing the
      subscription wait for its calls in progress, except inside callbacks of the library.
    * `dxfc_dxfeed_get_last_event()` and `dxfc_dxfeed_get_last_event_if_subscribed()` fill a Quote with its last value
      for a subscribed symbol; without a subscription the event is not changed, and the second function says so.
    * The description of `dxfc_dxendpoint_await_not_connected()` names `dxfc_dxendpoint_close_and_await_termination()`.
    * The description of the `PUBLISHER` role no longer claims that its feed has no last events.
