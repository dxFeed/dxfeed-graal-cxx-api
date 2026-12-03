* **\[MDAPI-688]\[C++]** Added `EventQueue`: the events of a subscription are taken by polling on a thread of the
  application instead of the listeners.
  * `EventQueue::create(subscription)` creates the queue on a subscription before its symbols are added.
  * `poll(timeout, limit)` returns the status (`EVENTS`, `NO_EVENTS` after the timeout or `wakeUp()`, `CLOSED`) and the
    events. The events that cannot be converted are skipped and reported to `ErrorManager`.
  * `wakeUp()`, `close()` (also by closing the subscription) and `getDroppedEvents()`.
