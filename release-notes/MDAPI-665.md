* **\[MDAPI-665]\[C++]** Added `LoginHandler` (experimental): a named source of the tokens of the connections that
  answers the login requests of the servers from a C++ function and renews a token without a restart.
    * `LoginHandler::create(function, initialToken)` makes a handler with a unique name; `address()` adds
      `login=callback:<name>` to a QTP or dxLink address; `setToken()` replaces the current token.
    * The function gets a `std::shared_ptr<LoginRequest>` and the reason of the server; the request is answered with
      `complete(token)` or `fail(message)` within the call or later on another thread. A request dropped without an
      answer is failed, as is the request of a function that throws (the exception goes to `ErrorManager`).
    * The destructor of the handler clears the token and fails the pending requests; the function is not called after
      it returns or after `dxfcpp::shutdown()`.
    * Since SDK 3.20 an address with `[login=callback:<name>]` always selects the handler with that name (before, it
      was a basic login of the user `callback`).
    * Added `LoginHandlerSample` and the "Authentication" section of the README.
