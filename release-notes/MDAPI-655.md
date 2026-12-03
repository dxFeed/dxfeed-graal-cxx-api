* **\[MDAPI-655]\[C++]** `Tools NetTest` publishes and receives Quote, as the NetTest of the other APIs does.
    * `--event Quote`: Quote has the `ticker` contract like Trade, and the consumer measures its lag from its time (the
      later of the bid and ask times) and its nanosecond part.
    * The tests of the kit can take the kit of the specification from another directory: the CMake cache variable
      `DXFCXX_NETTEST_KIT_DIR`.
