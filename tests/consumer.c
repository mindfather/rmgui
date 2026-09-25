/*
 * A consumer that knows only the installed umbrella header and the link
 * contract `librmgui.a libckdl.a -lm`: the archive must report the version
 * and ABI generation of the headers it was staged with, and the KDL codec
 * (the one archive member that needs libckdl.a) must reject an unknown key
 * rather than install a silently incomplete declaration.
 */
#include "rmgui/rmgui.h"

#include <stdio.h>
#include <string.h>

int main(void)
{
    static const char unknown_key[] =
        "schema 1\n"
        "template button {\n"
        "    no-such-field 3\n"
        "}\n";
    char error[RMGUI_STYLE_ERROR_CAP] = "";
    rmgui_style_snapshot_t *snapshot = NULL;
    int failures = 0;

    if (rmgui_abi_version() != RMGUI_ABI_VERSION) {
        printf("FAIL archive ABI %d, headers ABI %d\n", rmgui_abi_version(),
               RMGUI_ABI_VERSION);
        ++failures;
    }
    if (strcmp(rmgui_version(), RMGUI_VERSION_STRING) != 0) {
        printf("FAIL archive version %s, headers version %s\n",
               rmgui_version(), RMGUI_VERSION_STRING);
        ++failures;
    }
    if (rmgui_style_decode_kdl_text(unknown_key, sizeof unknown_key - 1u,
                                 &snapshot, error, sizeof error) == 0 ||
        snapshot != NULL || error[0] == '\0') {
        printf("FAIL an unknown template key decoded (snapshot=%p error=\"%s\")\n",
               (void *)snapshot, error);
        rmgui_style_release(snapshot);
        ++failures;
    }
    if (failures != 0)
        return 1;
    printf("consumer: rmgui %s ABI %d via <rmgui/rmgui.h>; unknown key "
           "rejected (%s) PASS\n", rmgui_version(), rmgui_abi_version(), error);
    return 0;
}
