# host.h contracts

host.h — optional, host-owned services; no library global state.

## `rmgui_host_t`

All callbacks are optional and synchronous; context and the record are
borrowed while used. Clipboard get writes at most capacity UTF-8 bytes
(no terminator required) and their count to length; returns 0 on success,
-1 without changing outputs on refusal, including insufficient capacity.
Clipboard set copies bytes before returning 0, or returns -1 on refusal.
The host must not reenter the field from a callback. Rectangle coordinates
are logical framebuffer pixels. Cursor requests follow input.h arbitration.
