* **\[MDAPI-642]\[C++]** `DXPublisher::publishEvents` converts a batch of events to the native list in one arena:
  a few heap allocations per batch instead of a few per event. The C++ part of the call takes half to two thirds of
  the time it took in v9.0.0, and the whole call is 5–12 % faster, more for larger batches.
    * Added `EventMapper::toGraalListInArenaUnique` and `EventMapper::freeGraalListInArena`.
