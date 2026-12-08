# dxFeed Graal CXX API Samples

## Useful addresses

* "demo.dxfeed.com:7300"
  Address of free dxFeed demo feed with some test symbols that tick 24/7 and select delayed data.
* "ondemand:demo.dxfeed.com:7680"
  Address of free dxFeed on-demand data replay service feed that gives full historically access to
  data
* "http://dxfeed.s3.amazonaws.com/masterdata/ipf/demo/mux-demo.ipf.zip"
     URL for instrument profiles for everything provided in demo feed.

The username for free demo services is "demo" and password is "demo".
  Access to the free demo services is configured by default in the provided `dxfeed.system.properties` file.

The Samples packages have all the samples in `bin/`, with one `dxfeed.system.properties` (the demo feed) and the data
files of the samples; run the samples from `bin/`. OnDemandSample sets the address of the on-demand service in code.

## DXFeedTimeAndSalesSample

The cross-platform UI sample in `cpp/UI/DXFeedTimeAndSalesSample` uses Dear ImGui, GLFW, and OpenGL. CMake uses the
pinned UI sources from `third_party` when they are present (for example, in the Full Source Bundle) and downloads them
otherwise. The data endpoint is selected through the `dxfeed.system.properties` file of the working directory: the
build copies the sample's file next to the executable.

The sample is built when its dependencies are found (on Linux, the OpenGL and the X11 or Wayland development
packages); see `DXFCXX_BUILD_UI_SAMPLES` in [How To Build](../HOW_TO_BUILD.md#ui-samples).

Build and run the `DXFeedTimeAndSalesSample` target, enter a symbol such as `AAPL`, then press Enter or **Subscribe**.
The table keeps the latest 30 trades of the last hour. Feed callbacks accumulate `TimeSeriesTxModel` transactions in a
synchronized mailbox; the window reads the newest immutable view on each frame, so dxFeed does not need a UI-specific
executor.
Regional symbols are supported as well: for `AAPL&Q`, TimeAndSale remains subscribed to `AAPL&Q`, while Profile uses
the composite symbol `AAPL` so that the instrument description is still available.

On Linux, the sample builds GLFW with every backend whose development packages are installed, X11, Wayland or both,
and selects one when the window opens: the one of `XDG_SESSION_TYPE` (`wayland` or `x11`); without it (for example,
under WSLg) X11 when `DISPLAY` is set, otherwise Wayland. The chosen one is printed as `GLFW platform: ...`.
`-DDXFCXX_SAMPLE_GLFW_BUILD_WAYLAND=ON` makes the Wayland backend required.

On Wayland, the window has a title bar and buttons when the compositor draws them (KDE) or when libdecor is installed
(GNOME, WSLg): `sudo apt-get install libdecor-0-plugin-1-gtk`. Otherwise GLFW draws only plain borders.

The snapshot accumulator can be tested without a display or network connection:

```shell
ctest --test-dir <build-directory> -R DXFeedTimeAndSalesStoreTest --output-on-failure
```

For an integration smoke test, run the application against the demo endpoint, subscribe to `AAPL`, verify that the
description appears and the table stays at 30 rows or fewer, then switch to `AAPL&Q`. Verify that regional trades are
shown, the composite `AAPL` profile still supplies the description, and rows from the previous subscription are
cleared.

## DXFeedMarketDepthSample

The UI sample in `cpp/UI/DXFeedMarketDepthSample` is the twin of the Swing `DXFeedMarketDepth` of dxFeed Java API. It is
built with the other UI samples (Dear ImGui, GLFW and OpenGL, see above) and reads the endpoint from the
`dxfeed.system.properties` file next to the executable.

Run the `DXFeedMarketDepthSample` target: it shows the book of `AAPL` at once, or of the symbol of its first argument
(`DXFeedMarketDepthSample MSFT`). To change the symbol, enter another one and press Enter or **Subscribe**. The window
shows the description of the instrument from `Profile` and two tables, **Bid** (buy) and **Ask** (sell), the best price
first, with the exchange, the market maker, the price, the size, the scope, the source and the time of each order.
The filter (which scopes of orders are shown, see `OrderBookModelFilter`) and the lot size (the multiplier of the sizes
of the composite, regional and aggregate orders) change the book at once. For `AAPL&Q` the book is built for `AAPL&Q`,
and `Profile` uses the composite symbol `AAPL`.

`OrderBookModel` is not thread-safe, so the sample gives it an `InPlaceExecutor` and runs it from the render loop: the
model and its listener work on the UI thread, as the Swing sample does with its Swing executor. The listener only marks
the book as changed; the render loop copies it into a synchronized mailbox once per frame. The `Profile` description
comes to the same mailbox from a dxFeed thread, and the window reads the newest copy on each frame. Each side keeps at
most 1000 orders.

The mailbox and the number formatting can be tested without a display or network connection:

```shell
ctest --test-dir <build-directory> -R DXFeedMarketDepthMailboxTest --output-on-failure
```

## DXFeedPriceLevelBookSample

The window sample in `cpp/UI/DXFeedPriceLevelBookSample` shows the price level book (market by price) of a symbol:
two tables, the bid and the ask levels with the price and the total size of the orders at it, the best price first.
It is built like `DXFeedTimeAndSalesSample` (Dear ImGui, GLFW, OpenGL; the same dependencies, the same
`DXFCXX_BUILD_UI_SAMPLES` option and the same `dxfeed.system.properties` next to the executable).

The book is the `PriceLevelBook` of the console sample `cpp/Model/PriceLevelBookSample`, which aggregates the orders of
a market-by-order source (`NTV` by default; `GLBX` and others where the feed has them). Run it from the directory of
the executable: `DXFeedPriceLevelBookSample [symbol [source]]`; it starts with `AAPL`. In the window, enter another
symbol or source and press Enter or **Apply**; the depth (0 means all the levels) and the aggregation period of the
notifications are changed on the running book. Feed callbacks hand the levels over to a synchronized mailbox, and the
window reads the newest immutable view on each frame.

The mailbox and the formatting can be tested without a display or network connection:

```shell
ctest --test-dir <build-directory> -R DXFeedPriceLevelBookMailboxTest --output-on-failure
```

## Terminal samples: DXFeedTimeAndSalesTuiSample and DXFeedCandleChartTuiSample

The terminal twins of the two UI samples are in `cpp/Console`. They draw with [Portals](https://github.com/ttldtor/portals)
and take the data from the same stores as their window samples (`TimeAndSalesStore`, `CandleStore`), so a change of the
data model is made once. They are built on Windows and Linux with a C++23 compiler (Portals does not support macOS yet);
otherwise the configuration prints one line and skips them together with `MarketDepthModelSample`.

```shell
DXFeedTimeAndSalesTuiSample [symbol [hours]]
DXFeedCandleChartTuiSample [symbol] [period] [--ascii]
```

The symbol is `AAPL` by default. TimeAndSale is a time series, so the trades are requested for the last hour
(`hours` sets another period); a symbol without trades in that time shows an empty table. The period of the
candles is `1m`, `5m`, `15m`, `1h`, `1D` (by default) or `1W`; it can be a part of the symbol (`AAPL{=1m}`).
`--ascii` draws the candles with ASCII characters. A line above the chart shows the last candle; a time scale
under it shows the start of every few candles (the local time for a period shorter than a day, the date in UTC
otherwise). The endpoint is set by `dxfeed.system.properties` of the working directory, as for the UI samples.

Both samples have input fields for their parameters: Symbol and Hours (the trades), Symbol and Period (the
candles; the symbol may carry the period, `AAPL{=1m}`, and then it wins). Tab and Shift+Tab move the focus between
the table or the charts and the fields. A field keeps what is typed until Enter (Portals `EditMode::EXPLICIT`):
Enter publishes the text to the model of the field, and the sample applies it and returns the focus. Esc in an
edited field brings the applied value back, Esc in a field that shows it returns the focus. An
invalid input (an empty symbol, hours that are not a whole positive number, an unknown period) is reported in the
status line and leaves the subscription as it was. Portals offers a typed character to the scene before the
focused field, so the scene keys work only while no field has the focus: q or Esc quit, and in the candle sample
1-6 change the period (the Period field shows it) and `r` and `m` switch the indicators. Ctrl+C and F10 quit
wherever the focus is.

The candle sample has two indicators, both off at first, each in its own panel under the volume, under the same
candles: RSI(14) of the closes (the smoothing of Wilder) as bars from 50, green above it and red below, and the
histogram of MACD(12,26,9) (the line minus the signal) as bars from zero. A panel is scaled to the values on the
screen, so a caption over it shows the newest values: RSI with its zone (above 70 overbought, below 30 oversold) and
the range on the screen; the line, the signal and the histogram of MACD and the side of the line. They are
computed over all the candles the sample holds, so the first columns are not empty when the history is long
enough. The functions are in `Indicators.hpp` next to the sample and have a unit test.

Feed callbacks change a synchronized mailbox, and a timer of the Portals scheduler takes the
newest view ten times a second, so the samples sleep between the changes.