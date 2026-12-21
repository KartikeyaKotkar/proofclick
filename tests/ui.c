// Exercise the real controls with a private HOME, X server and audio sink.
#define main proofclick_ui_main
#include "../src/ui.c"
#undef main
#include <assert.h>

int main(void)
{
    gtk_init(NULL, NULL);
    GtkApplication *app = gtk_application_new(NULL, G_APPLICATION_NON_UNIQUE);
    assert(g_application_register(G_APPLICATION(app), NULL, NULL));
    AppState st = {.sound_fds = {-1, -1, -1}};
    on_activate(app, &st);
    assert(st.daemon_pid > 0);
    on_activate(app, &st);
    assert(read_running_pid() == st.daemon_pid);
    gtk_switch_set_active(GTK_SWITCH(st.autostart_switch), TRUE);
    assert(is_autostart_enabled());
    gtk_combo_box_set_active(GTK_COMBO_BOX(st.sound_dropdown), 2);
    assert(load_saved_sound() == 2);
    assert(st.daemon_pid > 0);
    on_test_snap(NULL, &st);
    assert(st.audio);
    gtk_switch_set_active(GTK_SWITCH(st.toggle_switch), FALSE);
    assert(!read_running_pid());
    gtk_switch_set_active(GTK_SWITCH(st.autostart_switch), FALSE);
    assert(!is_autostart_enabled());
    g_usleep(150000);
    ca_context_destroy(st.audio);
    gtk_widget_destroy(st.window);
    g_object_unref(app);
}
