* **\[MDAPI-213]\[C++]** Samples: `DXFeedMarketDepthSample`, a window with the order book of a symbol.
    * It is the twin of the Swing `DXFeedMarketDepth` of dxFeed Java API on `OrderBookModel`: the symbol field, the
      description of the instrument from `Profile` and the tables of the bid and the ask orders with the exchange, the
      market maker, the price, the size, the scope, the source and the time.
    * The filter of the book and the lot size can be changed in the window; the book changes at once. The symbol is
      `AAPL` at the start or the first argument of the command line.
    * It is built with the other UI samples (Dear ImGui and GLFW) when their dependencies are found.
