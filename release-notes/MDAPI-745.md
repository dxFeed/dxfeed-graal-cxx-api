* **\[MDAPI-745]\[C++]** Model: `IndexedEventModel` and `TimeSeriesEventModel`.
    * `IndexedEventModel<E>` and `TimeSeriesEventModel<E>` are the `IndexedEventModel` and `TimeSeriesEventModel` of
      dxFeed Java API over the Graal SDK: a model keeps the list of the events of one symbol in a consistent state
      (the snapshot and transaction logic is handled by the model) and returns it as a copy with `getEventsList()`.
    * The symbol, the size limit and, for the time series, the `fromTime` can be changed at any time, and the list is
      rebuilt; `attach`, `detach`, `close` and `clear` work as in `OrderBookModel`.
    * `IndexedEventModelListener<E>` and `TimeSeriesEventModelListener<E>` are called by the executor of the model once
      for each change of the list, for example for a whole transaction; `setExecutor` and `getExecutor` choose the
      executor (for example, `InPlaceExecutor`); errors of the listener go to `ErrorManager`.
    * The difference from `IndexedTxModel` and `TimeSeriesTxModel`, which pass the events of every transaction to the
      listener and do not keep a list, is described in the documentation of the classes. The change is additive.
