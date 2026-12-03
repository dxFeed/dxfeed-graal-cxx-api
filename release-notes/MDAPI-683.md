* **\[MDAPI-683]\[C++]** `Tools PerfTest` reports the heap and the garbage collections of the Graal isolate, as the
  PerfTest of the other APIs does: the lines `Isolate heap used`, `Isolate GC count (young/full)` and
  `Isolate GC time (young/full)` after `Peak CPU usage`, and five matching columns in the CSV format. A value the isolate
  does not give, such as the GC values of a G1 package, is `n/a` (an empty cell in the CSV).
