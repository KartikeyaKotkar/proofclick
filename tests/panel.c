// Run on a private display with a private HOME and ALSA capture.
#define main proofclick_ui_main
#include "../src/ui.c"
#undef main
#include "../src/panel.h"
#include <assert.h>
#include <X11/keysym.h>

static void settle(void)
{
    gint64 deadline = g_get_monotonic_time() + 180000;
    do {
        g_main_context_iteration(NULL, FALSE);
        g_usleep(2000);
    } while (g_get_monotonic_time() < deadline);
}

int main(void)
{
    AppState st = {.app = panel_application()};
    assert(g_application_register(st.app, NULL, NULL));
    panel_present(&st);
    settle();
    assert(st.open && st.daemon_pid > 0 && read_running_pid() == st.daemon_pid);
    panel_key(XK_Tab);
    panel_key(XK_space);
    assert(!read_running_pid());
    panel_key(XK_Return);
    assert(read_running_pid() > 0);
    panel_pointer(301, 246, true);
    assert(is_autostart_enabled());
    panel_pointer(301, 246, true);
    assert(!is_autostart_enabled());
    for (int i = 0; i < 12; i++) {
        panel_pointer(60 + (i % 3) * 74, 192, true);
        assert(load_saved_sound() == i % 3 && st.daemon_pid > 0);
    }
    panel_pointer(288, 195, true);
    settle();
    while (st.preview_pid)
        g_main_context_iteration(NULL, TRUE);
    assert(st.error == OK);
    settle();
    FILE *metrics = fopen("/proc/self/smaps_rollup", "r");
    if (metrics) {
        char line[256];
        while (fgets(line, sizeof line, metrics))
            if (g_str_has_prefix(line, "Rss:") || g_str_has_prefix(line, "Pss:"))
                fprintf(stderr, "Panel after preview %s", line);
        fclose(metrics);
    }
    panel_key(XK_Escape);
    assert(!st.open && read_running_pid() > 0);
    stop_daemon(&st);
    g_object_unref(st.app);
}
