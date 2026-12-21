// Exercise the real controls with a private HOME, X server and audio sink.
#define main proofclick_ui_main
#include "../src/ui.c"
#undef main
#include "../src/gtk.c"
#include <assert.h>

int main(void)
{
    gtk_init(NULL, NULL);
    GtkApplication *app = gtk_application_new(NULL, G_APPLICATION_NON_UNIQUE);
    assert(g_application_register(G_APPLICATION(app), NULL, NULL));
    AppState st = {.app = G_APPLICATION(app)};
    panel_present(&st);
    assert(st.daemon_pid > 0);
    panel_present(&st);
    assert(read_running_pid() == st.daemon_pid);
    gtk_switch_set_active(GTK_SWITCH(autostart_switch), TRUE);
    assert(is_autostart_enabled());
    gtk_combo_box_set_active(GTK_COMBO_BOX(sound_dropdown), 2);
    assert(load_saved_sound() == 2);
    assert(st.daemon_pid > 0);
    on_test_snap(NULL, &st);
    assert(st.preview_pid);
    gtk_switch_set_active(GTK_SWITCH(toggle_switch), FALSE);
    assert(!read_running_pid());
    gtk_switch_set_active(GTK_SWITCH(autostart_switch), FALSE);
    assert(!is_autostart_enabled());
    while (st.preview_pid)
        g_main_context_iteration(NULL, TRUE);
    assert(st.error == OK);
    gtk_widget_destroy(window);
    g_object_unref(app);
}
