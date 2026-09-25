/* rmgui_version.c — the archive's own record of the version and ABI it was
 * built as, so a consumer can detect headers and archive from different
 * releases. See rmgui.h for the contract. */
#include "rmgui.h"

const char *rmgui_version(void)
{
    return RMGUI_VERSION_STRING;
}

int rmgui_abi_version(void)
{
    return RMGUI_ABI_VERSION;
}
