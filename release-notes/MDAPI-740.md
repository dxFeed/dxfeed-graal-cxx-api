* **\[MDAPI-740]\[C++]** The `DailyCandle` event is supported, as in the Java, .NET, Go and Rust APIs.
    * The new `DailyCandle` class has the fields of `Candle` and is marked deprecated in the documentation: use
      `Candle`.
    * `EventTypeEnum::DAILY_CANDLE` is available and is found by the name `DAILY_CANDLE`, by the class name
      `DailyCandle` and by the SDK event class; a `DailyCandle` can be published and received through a
      subscription and `getLastEvent`.
    * `Candle` is no longer `final`.
