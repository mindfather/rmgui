# Input, editing and gestures

Input is host-routed: primary pointer presses/releases keep their original
meaning; `u.pointer.mods` carries SHIFT/CTRL/ALT/META and `clicks` is the
press count (zero means one). Non-primary buttons use AUX events; contacts
use TOUCH events with stable IDs. `KEY_CHAR` carries a Unicode scalar for
shortcuts only, never committed text. `TEXT` commits UTF-8; `COMPOSITION`
borrows preedit UTF-8 and byte-boundary cursor/selection offsets for one call.
Hosts route keys, text and composition to the focused element.

The `host` module's optional `rmgui_host_t` services are borrowed per field,
never global: clipboard get/set copy UTF-8 byte spans into caller storage,
text-input rectangles position IME candidates, and cursor requests let the
host arbitrate the OS cursor. `rmgui_input_result_t.cursor == NONE` makes no
request; an explicit ARROW restores the default. Fields request TEXT over
their text region. Missing services refuse the operation, not the event loop.

Fields borrow optional history records and `capacity * stride` byte storage
from `rmgui_field_history_t`; no editing allocation occurs. Adjacent typing
and same-direction deletions coalesce until navigation or another command.
Full rings overwrite their oldest edit; edits larger than one slot clear
history but still edit the text. Undo then editing discards redo. Attach
history before binding; adopt/bind clear its contents. Clipboard paste uses
the field's caller-owned clipboard scratch and refuses invalid UTF-8 or a
paste that does not fit in full. `rmgui_field_command` exposes copy, cut,
paste, select-all, undo and redo directly; CTRL/META + CHAR A/C/X/V/Z/Y
provides the shortcuts (SHIFT+Z redoes).

CTRL/ALT + LEFT/RIGHT or BACKSPACE/DELETE moves/deletes words; SHIFT extends
selection. ALT + HOME/END moves to a newline-delimited paragraph edge;
plain HOME/END retains text-edge motion. Word runs group ASCII letters,
digits/underscore, Latin-1 and
Latin Extended letters (excluding multiplication/division), whitespace and
punctuation separately. Other scripts, including CJK, are single-codepoint
words; this is a deterministic tier, not Unicode word-break segmentation.
Double-click selects that run, triple-click the newline-delimited paragraph;
shift-click and captured dragging extend selection. Caller-owned preedit
storage preserves composition between calls: the run is underlined inline
on the caret row, horizontally clipped without changing committed wrapping
until TEXT commits. ESC or focus loss cancels it. The field reports the IME
caret rectangle through the optional host callback. Glyph LAND/WIPE records
committed edits, including clipboard and undo/redo edits.

The `gesture` module consumes TOUCH events in caller-owned contact storage.
`rmgui_gesture_init` copies configurable pixel slops and millisecond
thresholds; `rmgui_gesture_input` receives nondecreasing host timestamps,
or NULL events for long-press timer ticks. Its plain result combines tap,
double-tap, long-press, pan and pinch flags with signed Q16 positions,
translation, scale and clockwise rotation in turns. Cancellation drains
remaining contacts without synthetic end gestures; excess contacts refuse
without changing state. Integer square root and CORDIC preserve native/wasm
results without floating point. The INPUT showcase page provides a clipboard
shim, composition simulator, modifier/click monitor and mouse-driven gesture
pad without depending on a platform clipboard or touch device. In Pinch mode,
horizontal dragging changes separation; Alt + vertical dragging rotates the
visible contact pair while panning it.
