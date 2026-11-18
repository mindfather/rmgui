# input.h contracts

input.h — the one input event and result every element input function
shares.

Key routing: the host delivers KEY and TEXT events only to the element it
considers focused (an open popup counts as focused while it is open);
every element acts on every KEY and TEXT event it is given. FOCUS_IN and
FOCUS_OUT only tell an element that the host's focus moved (its FOCUSED
bit), they never gate keys. Pointer events go to the element under the
pointer, and to the element holding the capture while it holds it.

## `rmgui_input_kind_t`

What an input event reports.

## `RMGUI_INPUT_KIND_POINTER_LEAVE`

pointer left the surface: clears hover/press, ends capture

## `RMGUI_INPUT_KIND_FOCUS_IN`

host focus moved onto the element

## `RMGUI_INPUT_KIND_FOCUS_OUT`

host focus left the element

## `rmgui_input_key_t`

A key the elements act on; hosts map their platform keys onto these.

## `RMGUI_INPUT_KEY_CHAR`

Unicode scalar in u.key.codepoint; never inserts text

## `RMGUI_INPUT_MOD_SHIFT`

KEY modifier bits (rmgui_input_t.u.key.mods).

## `rmgui_cursor_t`

Host cursor request. NONE leaves the host's current arbitration unchanged;
ARROW explicitly restores the default. Results are requests, not OS calls.

## `rmgui_input_t`

One event in logical framebuffer pixels. POINTER_PRESS/RELEASE are primary
only; clicks is 1, 2, 3... on press (0 is treated as 1). AUX button indices
are host-defined non-primary indices. Touch IDs remain stable until UP or
CANCEL. Composition offsets are UTF-8 byte boundaries, cursor &lt;= length
and selection is [selection_start, selection_end); text is borrowed only
for the call. TEXT commits; an empty composition cancels preedit.

## `rmgui_input_t.x`, `rmgui_input_t.y`, `rmgui_input_t.notches_x`, `rmgui_input_t.notches_y`, `rmgui_input_t.wheel`

WHEEL: positive detents move toward content end per axis

## `rmgui_input_t.utf8`, `rmgui_input_t.length`, `rmgui_input_t.text`

TEXT: borrowed for the call, length in bytes

## `rmgui_input_shape`

Copy *in to *out, filtering MOVE, PRESS, RELEASE and WHEEL positions
through `shape` stretched over `rect`. A position inside rect but below
the mask hit threshold is moved outside by changing x to rect.x - 1,
or rect.x + rect.w when rect.x == INT_MIN. Both are representable:
the latter is used only for a positive width. y and every other field
remain unchanged; LEAVE, KEY, TEXT and FOCUS events are copied unchanged.
NULL shape copies unchanged. NULL in/out is a no-op; in == out is allowed.
For grouped element input, rect must enclose all of its input regions.
Filtering does not cancel capture: the element handles the outside event
according to its normal drag/release contract.

## `rmgui_input_result_kind_t`

What an element reports for one event.

## `RMGUI_INPUT_RESULT_NONE`

nothing to report

## `RMGUI_INPUT_RESULT_ACTIVATE`

the element was activated (value: element-defined, 0 if none)

## `RMGUI_INPUT_RESULT_CHANGE`

the element's value changed (value: new value / index)

## `RMGUI_INPUT_RESULT_SUBMIT`

the element's value was submitted (field ENTER)

## `RMGUI_INPUT_RESULT_ACTION`

a command was picked (value: element's action/control enum)

## `RMGUI_INPUT_RESULT_OPEN`

a popup opened: the host re-declares its overlay nodes

## `RMGUI_INPUT_RESULT_CANCEL`

a popup closed without a pick, or ESC dropped a transient edit

## `RMGUI_INPUT_RESULT_REFUSED`

disabled primary press inside: value=0, consumed=1, captured=0

## `rmgui_input_result_t`

An element input function's report: what happened, and how the host
routes the next events.

## `rmgui_input_result_t.consumed`

1: the element used the event; the host must not route it further

## `rmgui_input_result_t.captured`

1: the element holds the pointer; route pointer events to it until 0

## `rmgui_input_result_t.repaint`

1: the element's painted state changed

## `rmgui_input_result_t.cursor`

NONE unless the element requests an interactive cursor
