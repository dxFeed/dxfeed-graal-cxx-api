* **\[MDAPI-821]\[C++]** Windows: a program linked with the static library and the static C runtime (`/MT`, the
  `-static-mt` archives) no longer crashes or hangs at exit while the library releases a closed endpoint.
    * On all platforms the exit handler of the library waits also for the objects that the library is releasing in the
      background. The whole wait is still limited to 2 seconds.
