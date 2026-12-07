* **\[MDAPI-748]\[C++]** Added the experimental `TapeWriter` class and `TapeWriterSample`: QD tapes (text or binary)
  written by the native tape writer of the SDK, without an endpoint, a publisher or a Graal isolate.
    * `TapeWriter` owns the writer (move-only, closes it in the destructor), finds records and fields by name, writes a
      record at a time (`beginRecord`, `setDouble`, `setWideDecimal`, `setString`, ..., `endRecord`, or `writeRecord`)
      and ends batches (`endBatch`).
    * The errors of the writer are exceptions that name the record or the field: `InvalidArgumentException` for a wrong
      argument, `RuntimeException` for the rest.
    * `TapeWriter::isAvailable()` tells whether the SDK library has the writer.
    * The constructor throws `RuntimeException` for an address in a directory that does not exist.
    * The API now needs the Graal Native SDK 3.20.0 or newer.
