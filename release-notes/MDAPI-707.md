* **\[MDAPI-707]\[C++]** Tools: NetTest hides the logins, passwords and tokens of the address and of the `-D` system
  properties in the `--summary` file and in its messages on stderr, as Diagnose does.
    * The `args`, `config.address`, `error` and `connectors[].address` fields of the summary and the error and warning
      messages show `***` instead of the value of a login, user, password or token key and of `user:password@`;
      the names and types of the fields stay the same.
    * The rule of Diagnose also hides a value with blanks around `=` (`password = x`), a `-D` key without a dot
      (`-Duser=x`) and a password with `//` or `=` in `user:password@` (`tls+me:pa//ss@host`).
