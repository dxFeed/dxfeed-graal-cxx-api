* **\[MDAPI-655]\[C++]** `Tools NetTest` publishes and receives Quote and takes the events by polling, as the NetTest
  of the other APIs does.
    * `--event Quote`: Quote has the `ticker` contract like Trade, and the consumer measures its lag from its time (the
      later of the bid and ask times) and its nanosecond part.
    * The tests of the kit can take the kit of the specification from another directory: the CMake cache variable
      `DXFCXX_NETTEST_KIT_DIR`.
    * `--delivery poll` on `c`: each instance takes the events from the `EventQueue` of its subscription on a thread of
      its own instead of a listener; the summary has `config.delivery`.
