* **\[MDAPI-749]\[C++]** Samples: Portals is updated to v0.7.0, and DXFeedCandleChartSample and
  DXFeedTimeAndSalesSample have terminal twins.
    * DXFeedCandleChartTuiSample draws the candles and the volume of a symbol in the terminal;
      DXFeedTimeAndSalesTuiSample shows the latest trades in a table, the newest first. Both take the data from the
      stores of their window samples.
    * The candles have a time scale under them and the last candle above them; the volume is shown in the fixed-point
      notation with the thousands separated (`47,184,000`).
    * Optional arguments: the symbol (`AAPL` by default) and, for the candles, the period (`1m`, `5m`, `15m`, `1h`,
      `1D`, `1W`) and `--ascii`; the keys 1-6 change the period. The trades are requested for the last hour; the
      second argument of DXFeedTimeAndSalesTuiSample sets another period in hours. Quit with q, Esc or Ctrl+C.
    * Portals needs Windows or Linux and a C++23 toolchain: the terminal samples, MarketDepthModelSample included, are
      skipped with a message in the configuration log elsewhere (Portals does not support macOS yet).
    * MarketDepthModelSample works on the new version through the compatibility API of Portals as before.
