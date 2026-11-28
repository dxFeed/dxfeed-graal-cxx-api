* **\[MDAPI-650]\[C++]** `DXFeedSubscription::setSymbols`, `addSymbols`, `removeSymbols` and
  `DXFeed::getLastEventsPromises` convert a list of symbols to the native list in one arena: a few heap allocations per
  list instead of two per string symbol, and a string is copied straight from the element, without a `SymbolWrapper`.
  An option symbol of 16 characters takes about 75 ns instead of 230 ns, a short one about 40 ns instead of 125 ns;
  `removeSymbols` of 1,000–100,000 option symbols is about 25 % faster.
    * Added `SymbolWrapper::SymbolListUtils::toGraalListInArenaUnique` and
      `SymbolWrapper::SymbolListUtils::freeGraalListInArena`.
    * `DXPublisher::publishEvents` frees its list in an arena without a look at each event: a large list was freed in
      time that grew with the number of events times the number of arena blocks.
