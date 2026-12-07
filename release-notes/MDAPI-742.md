* **\[MDAPI-742]\[C++]** Added `InstrumentProfileWriter`: it writes instrument profiles to a file or to bytes in the
  Instrument Profile Format.
    * `InstrumentProfileWriter::writeToFile()` and `InstrumentProfileWriter::writeToBytes()` take a list of
      `InstrumentProfile`; the format (plain, `.zip` or `.gz`) follows the name, as in Java, and
      `InstrumentProfileReader` reads the data back with the custom fields.
    * The new sample `IpfWriteSample` writes profiles to a file and reads them back.
