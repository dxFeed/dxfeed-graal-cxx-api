* **\[MDAPI-743]\[C++]** Model: `OrderBookModel` and `OrderBookModelSample`.
    * `OrderBookModel` is the `OrderBookModel` of dxFeed Java API over the Graal SDK: it keeps the orders of all
      scopes, shows those that `OrderBookModelFilter` allows (the seven filters, a more detailed scope hides a less
      detailed one), applies the lot size, and returns the buy and sell orders as copies.
    * `OrderBookModelListener` is called by the executor of the model after each change; `setExecutor` and
      `getExecutor` choose the executor (for example, `InPlaceExecutor`); errors of the listener go to `ErrorManager`.
    * `OrderBookModelSample` prints the book: without an address it publishes the orders of several scopes to
      `LOCAL_HUB`, with an address it prints the best orders on every change.
    * The difference from `MarketDepthModel` is described in the documentation of both classes. The change is
      additive.
