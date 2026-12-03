* **\[MDAPI-685]\[C++]** The Graal Native SDK 3.20.0 is the default version.
    * QDS 3.359 and its default trading schedules: US equities trade 23/5 from Sunday 2026-12-06 21:00 ET, which
      opens the trade date 2026-12-07. The trading day of `NewYorkETH`, `XNAS`, `EquityUS`, `ARCX` and the other US
      equity venues, and the day of `OPRA` and `OPRA15`, end at 20:15 ET instead of midnight; the pre-market session
      of `NewYorkETH`, `XNAS`, `EquityUS` and `ARCX` starts at 21:00 ET of the previous day. The default schedules
      apply to every date, so with this version a trading day before 2026-12-07 ends at 20:15 ET too, and the days
      and sessions of a replay or a past date differ from those of an older version. New schedules: `XMOD`, `NEON`,
      `XCNQ`, `Gettex`, `Gettex_CERT`, `OPRA_GTH_EQ`, `OPRA15_GTH_IDX` and `OPRA15_GTH_ETF`; `XTSE` is in the time
      zone `Canada/Eastern` and has an after-market session from 16:15 to 17:00.
    * The libraries of the SDK, `oracle` and `oracle-g1` variants included, are built with GraalVM 25.6.
    * An address with `[login=callback:<password>]` (a basic login of a user named `callback`) now selects a login
      handler of that name and fails to connect if there is none: give such a user with `user=` and `password=`.
    * `Tools NetTest` follows the NetTest kit of the SDK 3.20.0, which has the `Quote` vectors.
