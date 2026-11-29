* **\[MDAPI-650]\[C++]** `DXFeedSubscription::setSymbols`, `addSymbols`, `removeSymbols` and
  `DXFeed::getLastEventsPromises` convert a list of symbols to the native list in one arena: a few heap allocations per
  list instead of two per string symbol, and a string is copied straight from the element, without a `SymbolWrapper`.
  The conversion of a list takes about a third of the time it took; `removeSymbols` of 1,000–100,000 option symbols is
  about 25 % faster.
    * Added `SymbolWrapper::SymbolListUtils::toGraalListInArenaUnique` and
      `SymbolWrapper::SymbolListUtils::freeGraalListInArena`.
