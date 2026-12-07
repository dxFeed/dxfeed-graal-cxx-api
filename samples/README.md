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

Build and run the `DXFeedTimeAndSalesSample` target: it subscribes to `AAPL` at once, or to the symbol of its first
argument (`DXFeedTimeAndSalesSample MSFT`). To change the symbol, enter another one and press Enter or **Subscribe**.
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

The symbol is `AAPL` by default. TimeAndSale is a time series, so the trades are requested for the last hour (`hours` sets
another period); a symbol without trades in that time shows an empty table. The period of the candles is `1m`, `5m`, `15m`, `1h`, `1D` (by default) or `1W`; it can
be a part of the symbol (`AAPL{=1m}`), and the keys 1-6 change it while the sample runs. `--ascii` draws the candles with
ASCII characters. A line above the chart shows the last candle; a time scale under it shows the start of every few
candles (the local time for a period shorter than a day, the date in UTC otherwise). The endpoint is set by `dxfeed.system.properties` of the working directory, as for the UI samples.
Quit with q, Esc or Ctrl+C. Feed callbacks change a synchronized mailbox, and a timer of the Portals scheduler takes the
newest view ten times a second, so the samples sleep between the changes.