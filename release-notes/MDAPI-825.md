* **\[MDAPI-825]\[C++]** Migrated to Graal Native SDK
  [v3.21.2](https://github.com/dxFeed/dxfeed-graal-native-sdk/releases/tag/v3.21.2) (QDS 3.360). The minimum
  version of the SDK is 3.21.1 now.
    * New order sources of the TMX exchanges: `OrderSource::TSX`, `OrderSource::tsx`, `OrderSource::TSXV` and
      `OrderSource::tsxv`. `TSX` and `TSXV` are full order books.
    * Endpoints of the roles `STREAM_FEED`, `STREAM_PUBLISHER` and `LOCAL_HUB` take the defaults of their properties
      from the system properties, as the other roles do. If your program sets such a property (`dxscheme.nanoTime`,
      `dxfeed.wildcard.enable` and others) for other endpoints only, set the opposite value on the builder of these
      ones: a property of the builder takes precedence.
    * `DXFeedSubscription::getSymbols()` and `DXFeedSubscription::getDecoratedSymbols()` no longer corrupt the heap when
      another thread changes the symbols at the same time.
    * The passwords and tokens of addresses are masked with `****` in the exception messages and logs of the SDK.
    * `TapeWriter` can compress and split tapes: it takes the options `compression`, `split` and others.
      `TapeWriter::getRecordNames()` has two more records, `Message` and `Configuration`, so the numbers of the records
      after them have changed: get a number with `TapeWriter::findRecord()`. A text tape does not take these two
      records: `TapeWriter::beginRecord()` throws `InvalidArgumentException`, so skip them in a loop over all records.
    * A wrong schedule definition gives other exception texts, and `Schedule::setDefaults()` checks more.
    * A record description with an id above 10000 is treated as corrupted; the system property
      `com.devexperts.qd.qtp.maxRecordId` changes the limit.
    * The library of the SDK is faster, but larger: about 94 MB instead of 55 MB on Linux, Windows and macOS arm64.
    * **Deprecated:** macOS x64 (Intel Macs) and iOS below 15.0. This is the last minor version of the API that supports
      them: the next one moves to the Graal Native SDK 4.0.0, which has no library for macOS x64 and needs iOS 15.0. A
      program for these platforms stays on this minor version.
