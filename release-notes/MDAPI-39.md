* **\[MDAPI-39]\[C++]** Samples: DXFeedCandleChartSample draws the candles and the volume of a symbol in a Dear ImGui
  and ImPlot window.
    * The period is chosen in the window (1m, 5m, 15m, 1h, 1D, 1W); the symbol and the period make the candle symbol
      (`AAPL{=15m}`), and a change of either subscribes again.
    * A symbol that cannot be subscribed and a missing connection show a message in the status line of the window.
    * The volume is shown in the fixed-point notation with the thousands separated (`47,184,000`).
    * The UI samples share one scaffold (`samples/cpp/UI/common`).
    * DXFeedCandleChartSample and DXFeedTimeAndSalesSample open with `AAPL` or with the symbol of their first argument.
