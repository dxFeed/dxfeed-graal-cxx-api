* **\[MDAPI-692]\[C++]** `Tools`: NetTest and Qds follow the tape rules of the NetTest specification of Graal Native
  SDK 3.20.0.
  * `NetTest p` waits until its endpoints have processed what was published before it closes them, so a tape
    (`tape:` address) gets the records still in its buffer; a failed wait ends the run with exit code 1.
  * `NetTest p` with the role `PUBLISHER` and a tape prints a warning: the tape drops its oldest records when it falls
    behind, while `--role STREAM_PUBLISHER` (or `-c stream`) slows the publisher down instead.
  * The help of `Qds` describes the records that `connect` drops when its tape falls behind the stream or history
    contract.
