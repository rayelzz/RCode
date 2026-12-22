/* Start at login (os/autostart_posix.c) under a temporary HOME: set, read back with its program (a path with a space
 * and an "&" in it), followed to a moved program, turned off; nothing there reads as off. */
#include "unit.h"
#include "os/autostart.h"
#include "base/util.h"
#include "base/channel.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void test_autostart(void) {
#ifndef _WIN32
    char home[256];
    snprintf(home, sizeof home, "/tmp/rcode-unit-home-%d", (int)((long long)(yc_now() * 1000) % 1000000));
    const char *was = getenv("HOME"), *xdg = getenv("XDG_CONFIG_HOME");
    char *keep = was ? yc_strdup(was) : NULL, *keep_xdg = xdg ? yc_strdup(xdg) : NULL;
    unit_setenv("HOME", home);
    unit_unsetenv("XDG_CONFIG_HOME");
    char *exe = NULL;
    CHECK(!yc_autostart_get(&exe) && !exe);
    CHECK(yc_autostart_set(true, "/Apps/My Tools & Co/rcode"));
    CHECK(yc_autostart_get(&exe) && exe && !strcmp(exe, "/Apps/My Tools & Co/rcode"));
    free(exe);
    yc_autostart_follow("/Applications/" RCODE_APP_NAME ".app/Contents/MacOS/" RCODE_APP_NAME);   /* moved: written for the new place */
    CHECK(yc_autostart_get(&exe) && exe && !strcmp(exe, "/Applications/" RCODE_APP_NAME ".app/Contents/MacOS/" RCODE_APP_NAME));
    free(exe);
    {   /* it starts the resident process: `rcode --core` */
        char *path = yc_printf("%s/%s", home,
#ifdef __APPLE__
                               "Library/LaunchAgents/" RCODE_BUNDLE_ID ".tray.plist");
#else
                               ".config/autostart/" RCODE_BUNDLE_ID ".desktop");
#endif
        size_t n = 0;
        char *all = yc_read_file(path, 1 << 16, &n);
        CHECK(all && strstr(all, "--core"));
#ifdef __APPLE__
        CHECK(all && strstr(all, "<string>" RCODE_BUNDLE_ID ".tray</string>"));
#ifndef RCODE_RELEASE
        char *formal = yc_printf("%s/Library/LaunchAgents/com.rayelzz.rcode.tray.plist", home);
        CHECK(!yc_file_exists(formal));
        free(formal);
#endif
#endif
        free(all);
        free(path);
    }
    CHECK(yc_autostart_set(false, NULL) && !yc_autostart_get(NULL));
    CHECK(yc_autostart_set(false, NULL));   /* off again: still fine */
    yc_autostart_follow("/x/rcode");   /* off: following does not turn it on */
    CHECK(!yc_autostart_get(NULL));
    if (keep) unit_setenv("HOME", keep); else unit_unsetenv("HOME");
    if (keep_xdg) unit_setenv("XDG_CONFIG_HOME", keep_xdg);
    free(keep);
    free(keep_xdg);
    char *cmd = yc_printf("rm -rf '%s'", home);
    if (system(cmd) != 0) {}
    free(cmd);
#endif
}
