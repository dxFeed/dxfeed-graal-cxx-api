* **\[MDAPI-215]\[C++]** Samples: DXFeedPriceLevelBookSample shows the price level book of a symbol in a window.
    * Two tables list the bid and the ask levels (price and total size, the best price first) from the market-by-order
      source of the symbol (`NTV` by default); the sizes are shown in the fixed-point notation with the thousands
      separated.
    * The symbol, the source, the depth and the aggregation period can be changed in the window. Optional arguments:
      the symbol (`AAPL` by default) and the source.
    * The book is the `PriceLevelBook` of the console PriceLevelBookSample. The notification of the book that is
      scheduled when the book is closed is cancelled and does not touch the closed book; setting the aggregation
      period to 0 sends the pending notification at once instead of dropping it.
