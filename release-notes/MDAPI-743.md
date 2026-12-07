* **\[MDAPI-743]\[C++]** Model: `OrderBookModel` and `OrderBookModelSample`.
    * `OrderBookModel` is the `OrderBookModel` of dxFeed Java API over the Graal SDK: it keeps the orders of all
      scopes, shows those that `OrderBookModelFilter` allows (the seven filters, a more detailed scope hides a less
      detailed one), applies the lot size, and returns the buy and sell orders as copies.
    * `OrderBookModelListener` is called by the executor of the model after each change; `setExecutor` and
      `getExecutor` choose the executor (for example, `InPlaceExecutor`); errors of the listener go to `ErrorManager`.
    * `OrderBookModelSample` shows the book as two columns, BID and ASK (price, size, scope, exchange and source),
      the best prices on top, redrawn in place in a terminal on every change (in colors, with a status line: the state
      of the book, crossed prices highlighted, the order counts, the updates per second and the spread) and printed as
      plain text otherwise. `--source` shows only the orders of the given sources (`REGIONAL` matches both
      `REGIONAL_BID` and `REGIONAL_ASK`). Without an address it keeps publishing a changing book of all scopes to
      `LOCAL_HUB`; it runs until Ctrl+C or `--duration`.
    * The difference from `MarketDepthModel` is described in the documentation of both classes. The change is
      additive.
