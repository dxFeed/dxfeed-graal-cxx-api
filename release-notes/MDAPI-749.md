* **\[MDAPI-749]\[C++]** Samples: Portals is updated to v0.7.0, and DXFeedCandleChartSample and
  DXFeedTimeAndSalesSample have terminal twins.
    * DXFeedCandleChartTuiSample draws the candles and the volume of a symbol in the terminal;
      DXFeedTimeAndSalesTuiSample shows the latest trades in a table, the newest first. Both take the data from the
      stores of their window samples.
    * The candles have a time scale under them and the last candle above them; the volume is shown in the fixed-point
      notation with the thousands separated (`47,184,000`).
    * Optional arguments: the symbol (`AAPL` by default) and, for the candles, the period (`1m`, `5m`, `15m`,
      `1h`, `1D`, `1W`) and `--ascii`. The trades are requested for the last hour; the second argument of
      DXFeedTimeAndSalesTuiSample sets another period in hours.
    * Both samples have input fields for the parameters (Symbol and Hours; Symbol and Period), applied on Enter;
      Esc brings the applied value back. An invalid input is reported in the status line and keeps the
      subscription. Tab moves the focus between
      the fields and the table or the charts; q, Esc and, in the candle sample, 1-6 (period), `r` and `m`
      (indicators) work while no field has the focus; Ctrl+C and F10 quit anywhere.
    * DXFeedCandleChartTuiSample has two indicators, off by default, each in its own panel under the volume:
      RSI(14) as bars from 50 and the histogram of MACD(12,26,9) as bars from zero. The captions show the newest
      values: RSI with its zone and the range on the screen, the line, the signal and the histogram of MACD.
    * Portals needs Windows or Linux and a C++23 toolchain: the terminal samples, MarketDepthModelSample included, are
      skipped with a message in the configuration log elsewhere (Portals does not support macOS yet).
    * MarketDepthModelSample works on the new version through the compatibility API of Portals as before.
