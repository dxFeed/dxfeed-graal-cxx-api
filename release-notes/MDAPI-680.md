* **\[MDAPI-680]\[C++]** The collection overloads of `DXFeedSubscription`, `DXFeedTimeSeriesSubscription` and
  `DXPublisher::publishEvents` no longer `std::forward` the collection twice in one call, which clang-tidy reported
  as a use after move. No change in behaviour.
