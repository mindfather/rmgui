/*
 * A consumer that knows only the installed umbrella header and the link
 * contract `librmgui.a libckdl.a -lm`: the archive reports the version and
 * ABI generation of the headers it was staged with, and the style engine
 * keeps its declaration contract (decode rejects unknown keys and
 * out-of-range values without touching the destination; a valid negative
 * typography delta resolves).
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

static int failures;

static void expect(int condition, const char *what, const char *detail)
{
    if (condition)
        return;
    printf("FAIL %s (%s)\n", what, detail);
    ++failures;
}

/* Decoding `text` fails, names the failure, and leaves `*out` unchanged. */
static void expect_rejected(const char *text, const char *what)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t out;
    rmgui_style_snapshot_t sentinel;
    int rc;
    memset(&sentinel, 0x5a, sizeof sentinel);
    out = sentinel;
    rc = rmgui_style_decode_kdl(text, strlen(text), &out, error, sizeof error);
    expect(rc == -1 && error[0] != '\0' &&
               memcmp(&out, &sentinel, sizeof out) == 0,
           what, error);
}

int main(void)
{
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t style = *rmgui_style_builtin();
    rmgui_style_resolved_t rs;

    expect(rmgui_abi_version() == RMGUI_ABI_VERSION,
           "archive ABI matches the headers", "");
    expect(strcmp(rmgui_version(), RMGUI_VERSION_STRING) == 0,
           "archive version matches the headers", rmgui_version());

    expect_rejected("schema 1\ntemplate button {\n    no-such-field 3\n}\n",
                    "an unknown template key is rejected");
    expect_rejected("schema 1\ntemplate button {\n    pad-x 1000\n}\n",
                    "a value outside its schema row is rejected");

    /* typography.button -2 is inside its row (-8..48): a 14 px button
     * resolves at 12 px. */
    style.typography.button = -2;
    expect(rmgui_style_validate(&style, error, sizeof error) == 0,
           "a negative typography delta validates", error);
    expect(rmgui_style_resolve(&style, RMGUI_STYLE_CLASS_BUTTON,
                               RMGUI_STYLE_STATE_NORMAL, 14, 100, &rs) == 0 &&
               rs.font_px == 12,
           "a negative typography delta resolves", "button at 14 px, delta -2");

    if (failures != 0)
        return 1;
    printf("consumer: rmgui %s ABI %d via <rmgui/rmgui.h>; style contract "
           "PASS\n", rmgui_version(), rmgui_abi_version());
    return 0;
}
