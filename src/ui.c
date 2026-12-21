#include <canberra.h>
#include <errno.h>
#include <gtk/gtk.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const unsigned char snap_wav[] = {
#include "snap.inc"
};
static const unsigned char thock_wav[] = {
#include "thock.inc"
};
static const unsigned char pop_wav[] = {
#include "pop.inc"
};

static const unsigned char logo_svg[] = {
#include "logo.inc"
};

static const char *const SOUND_NAMES[] = {"snap", "thock", "pop"};
static const char *const SOUND_LABELS[] = {"Snap (Crisp)", "Thock (Warm)", "Pop (Soft)"};

typedef struct {
    GtkWidget *window;
    GtkWidget *status_label;
    GtkWidget *toggle_switch;
    GtkWidget *autostart_switch;
    GtkWidget *sound_dropdown;
    GPid daemon_pid;
    guint child_watch;
    bool updating_ui;
    int sound_idx;
    ca_context *audio;
    int sound_fds[3];
    char sound_paths[3][32];
} AppState;

static int open_memfd_file(const char *name, const unsigned char *data, size_t len)
{
    int fd = memfd_create(name, MFD_CLOEXEC);
    if (fd < 0)
        return -1;
    size_t offset = 0;
    while (offset < len) {
        ssize_t n = write(fd, data + offset, len - offset);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            close(fd);
            return -1;
        }
        offset += (size_t)n;
    }
    return fd;
}

static char *pidfile_path(void)
{
    return g_build_filename(g_get_user_runtime_dir(), "proofclick.pid", NULL);
}

static GPid read_running_pid(void)
{
    char *path = pidfile_path();
    char *contents = NULL;
    GPid found = 0;
    if (g_file_get_contents(path, &contents, NULL, NULL)) {
        long pid = strtol(contents, NULL, 10);
        if (pid > 0 && kill((pid_t)pid, 0) == 0) {
            char proc_path[64];
            snprintf(proc_path, sizeof(proc_path), "/proc/%ld/comm", pid);
            char *comm = NULL;
            if (g_file_get_contents(proc_path, &comm, NULL, NULL)) {
                g_strstrip(comm);
                if (strcmp(comm, "proofclick") == 0)
                    found = (GPid)pid;
                g_free(comm);
            }
        }
        g_free(contents);
    }
    g_free(path);
    return found;
}

static void write_pidfile(GPid pid)
{
    char *path = pidfile_path();
    char buf[32];
    snprintf(buf, sizeof(buf), "%ld\n", (long)pid);
    g_file_set_contents(path, buf, -1, NULL);
    g_free(path);
}

static void remove_pidfile(void)
{
    char *path = pidfile_path();
    unlink(path);
    g_free(path);
}

static char *sound_config_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "proofclick", "sound", NULL);
}

static int load_saved_sound(void)
{
    char *path = sound_config_path();
    char *contents = NULL;
    int idx = 0;
    if (g_file_get_contents(path, &contents, NULL, NULL)) {
        g_strstrip(contents);
        for (int i = 0; i < 3; i++) {
            if (strcmp(contents, SOUND_NAMES[i]) == 0) {
                idx = i;
                break;
            }
        }
        g_free(contents);
    }
    g_free(path);
    return idx;
}

static void save_sound(int idx)
{
    char *path = sound_config_path();
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
    g_file_set_contents(path, SOUND_NAMES[idx], -1, NULL);
    g_free(path);
}

static char *autostart_path(void)
{
    const char *cfg = g_get_user_config_dir();
    return g_build_filename(cfg, "autostart", "proofclick.desktop", NULL);
}

static bool is_autostart_enabled(void)
{
    char *path = autostart_path();
    bool exists = g_file_test(path, G_FILE_TEST_EXISTS);
    g_free(path);
    return exists;
}

static char *find_daemon_binary(void)
{
    char exe[4096];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof(exe) - 1);
    if (n > 0) {
        exe[n] = '\0';
        char *dir = g_path_get_dirname(exe);
        char *sibling = g_build_filename(dir, "proofclick", NULL);
        g_free(dir);
        if (g_file_test(sibling, G_FILE_TEST_IS_EXECUTABLE))
            return sibling;
        g_free(sibling);
    }
    char *in_path = g_find_program_in_path("proofclick");
    if (in_path)
        return in_path;
    return g_strdup("proofclick");
}

static void set_status_text(AppState *st, bool active, const char *detail)
{
    if (!st->status_label)
        return;
    if (active) {
        gtk_label_set_markup(GTK_LABEL(st->status_label),
                             "<span weight='bold' foreground='#2ec27e'>● Watching clipboard</span>");
    } else if (detail) {
        char *escaped = g_markup_escape_text(detail, -1);
        char *markup = g_strdup_printf("<span weight='bold' foreground='#e01b24'>● %s</span>", escaped);
        gtk_label_set_markup(GTK_LABEL(st->status_label), markup);
        g_free(markup);
        g_free(escaped);
    } else {
        gtk_label_set_markup(GTK_LABEL(st->status_label),
                             "<span weight='bold' foreground='#77767b'>○ Paused</span>");
    }
}

static void stop_daemon(AppState *st)
{
    if (st->daemon_pid > 0) {
        if (st->child_watch) {
            g_source_remove(st->child_watch);
            st->child_watch = 0;
        }
        kill((pid_t)st->daemon_pid, SIGTERM);
        while (waitpid((pid_t)st->daemon_pid, NULL, 0) < 0 && errno == EINTR)
            ;
        g_spawn_close_pid(st->daemon_pid);
        st->daemon_pid = 0;
    }
    remove_pidfile();
}

static void on_daemon_exit(GPid pid, gint wait_status, gpointer user_data)
{
    AppState *st = user_data;
    if (st->daemon_pid != pid) {
        g_spawn_close_pid(pid);
        return;
    }
    g_spawn_close_pid(pid);
    st->daemon_pid = 0;
    st->child_watch = 0;
    remove_pidfile();

    st->updating_ui = true;
    gtk_switch_set_active(GTK_SWITCH(st->toggle_switch), FALSE);
    st->updating_ui = false;

    if (WIFEXITED(wait_status) && WEXITSTATUS(wait_status) != 0)
        set_status_text(st, false, "Watcher stopped. Check clipboard access.");
    else
        set_status_text(st, false, NULL);
}

static bool start_daemon(AppState *st)
{
    if (st->daemon_pid > 0)
        return true;

    GPid existing = read_running_pid();
    if (existing > 0) {
        st->daemon_pid = existing;
        set_status_text(st, true, NULL);
        return true;
    }

    char *bin = find_daemon_binary();
    char *argv[] = {bin, "--sound", (char *)SOUND_NAMES[st->sound_idx], NULL};
    GError *err = NULL;
    GPid pid = 0;

    gboolean ok = g_spawn_async(NULL, argv, NULL,
                                G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH,
                                NULL, NULL, &pid, &err);
    g_free(bin);

    if (!ok) {
        g_printerr("proofclick-ui: %s\n", err->message);
        set_status_text(st, false, "Failed to start ProofClick");
        if (err)
            g_error_free(err);
        return false;
    }

    st->daemon_pid = pid;
    write_pidfile(pid);
    st->child_watch = g_child_watch_add(pid, on_daemon_exit, st);
    set_status_text(st, true, NULL);
    return true;
}

static gboolean on_toggle_changed(GtkSwitch *sw, gboolean active, gpointer user_data)
{
    AppState *st = user_data;
    if (st->updating_ui)
        return FALSE;

    if (active) {
        if (!start_daemon(st)) {
            st->updating_ui = true;
            gtk_switch_set_active(sw, FALSE);
            st->updating_ui = false;
            return TRUE;
        }
    } else {
        stop_daemon(st);
        set_status_text(st, false, NULL);
    }
    return FALSE;
}

static gboolean on_autostart_changed(GtkSwitch *sw, gboolean active, gpointer user_data)
{
    (void)user_data;
    g_autofree char *path = autostart_path();
    if (!active) {
        if (unlink(path) == 0 || errno == ENOENT)
            return FALSE;
        perror("proofclick-ui: remove autostart");
    } else {
        g_autofree char *dir = g_path_get_dirname(path);
        // AppImage mount paths expire when the application exits.
        const char *image = g_getenv("APPIMAGE");
        g_autofree char *exe = g_file_read_link("/proc/self/exe", NULL);
        const char *binary = image && g_path_is_absolute(image) ? image : exe;
        if (binary && !strpbrk(binary, "\r\n") && g_mkdir_with_parents(dir, 0755) == 0) {
            g_autoptr(GString) command = g_string_new("\"");
            for (const char *c = binary; *c; c++) {
                if (strchr("\"$`\\", *c))
                    g_string_append_c(command, '\\');
                if (*c == '%')
                    g_string_append_c(command, '%');
                g_string_append_c(command, *c);
            }
            g_string_append(command, "\" --start-watcher");
            g_autoptr(GKeyFile) entry = g_key_file_new();
            g_key_file_set_string(entry, "Desktop Entry", "Type", "Application");
            g_key_file_set_string(entry, "Desktop Entry", "Name", "ProofClick");
            g_key_file_set_string(entry, "Desktop Entry", "Exec", command->str);
            g_autoptr(GError) error = NULL;
            if (g_key_file_save_to_file(entry, path, &error))
                return FALSE;
            g_printerr("proofclick-ui: %s\n", error->message);
        }
    }
    gtk_switch_set_state(sw, !active);
    return TRUE;
}

static void init_preview(AppState *st)
{
    const unsigned char *wavs[3] = {snap_wav, thock_wav, pop_wav};
    const size_t wav_lens[3] = {sizeof(snap_wav), sizeof(thock_wav), sizeof(pop_wav)};
    for (int i = 0; i < 3; i++) {
        if (st->sound_fds[i] >= 0)
            continue;
        st->sound_fds[i] = open_memfd_file("proofclick.wav", wavs[i], wav_lens[i]);
        if (st->sound_fds[i] >= 0)
            snprintf(st->sound_paths[i], sizeof(st->sound_paths[i]), "/proc/self/fd/%d",
                     st->sound_fds[i]);
    }

    if (ca_context_create(&st->audio) == 0)
        ca_context_change_props(st->audio, CA_PROP_APPLICATION_NAME, "ProofClick", NULL);
    else
        st->audio = NULL;
}

static void on_test_snap(GtkButton *btn, gpointer user_data)
{
    (void)btn;
    AppState *st = user_data;
    if (!st->audio)
        init_preview(st);
    int idx = st->sound_idx;
    if (!st->audio || st->sound_fds[idx] < 0)
        return;
    int rc = ca_context_play(st->audio, 0, CA_PROP_MEDIA_FILENAME, st->sound_paths[idx], NULL);
    if (rc < 0 && rc != CA_ERROR_DISABLED)
        fprintf(stderr, "proofclick-ui: playback failed: %s\n", ca_strerror(rc));
}

static void on_sound_changed(GtkComboBox *combo, gpointer user_data)
{
    AppState *st = user_data;
    if (st->updating_ui)
        return;
    int sel = gtk_combo_box_get_active(combo);
    if (sel < 0 || sel >= 3)
        return;
    st->sound_idx = sel;
    save_sound(st->sound_idx);
    if (gtk_switch_get_active(GTK_SWITCH(st->toggle_switch))) {
        stop_daemon(st);
        start_daemon(st);
    }
}

static GtkWidget *make_row(const char *title, const char *subtitle, GtkWidget *control)
{
    GtkWidget *row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_top(row, 8);
    gtk_widget_set_margin_bottom(row, 8);
    gtk_widget_set_margin_start(row, 12);
    gtk_widget_set_margin_end(row, 12);

    GtkWidget *labels = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_hexpand(labels, TRUE);

    GtkWidget *t = gtk_label_new(title);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    char *markup = g_markup_printf_escaped("<b>%s</b>", title);
    gtk_label_set_markup(GTK_LABEL(t), markup);
    g_free(markup);
    gtk_label_set_mnemonic_widget(GTK_LABEL(t), control);
    atk_object_set_name(gtk_widget_get_accessible(control), title);

    GtkWidget *s = gtk_label_new(subtitle);
    gtk_widget_set_halign(s, GTK_ALIGN_START);
    gtk_style_context_add_class(gtk_widget_get_style_context(s), GTK_STYLE_CLASS_DIM_LABEL);

    gtk_container_add(GTK_CONTAINER(labels), t);
    gtk_container_add(GTK_CONTAINER(labels), s);
    gtk_container_add(GTK_CONTAINER(row), labels);

    gtk_widget_set_valign(control, GTK_ALIGN_CENTER);
    gtk_container_add(GTK_CONTAINER(row), control);
    return row;
}

static void on_activate(GtkApplication *app, gpointer user_data)
{
    AppState *st = user_data;
    if (st->window) {
        gtk_window_present(GTK_WINDOW(st->window));
        return;
    }

    GtkWidget *win = gtk_application_window_new(app);
    st->window = win;
    gtk_window_set_title(GTK_WINDOW(win), "ProofClick");
    gtk_window_set_icon_name(GTK_WINDOW(win), "proofclick");
    gtk_window_set_default_size(GTK_WINDOW(win), 400, -1);
    gtk_window_set_resizable(GTK_WINDOW(win), FALSE);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 14);
    gtk_widget_set_margin_top(root, 20);
    gtk_widget_set_margin_bottom(root, 20);
    gtk_widget_set_margin_start(root, 20);
    gtk_widget_set_margin_end(root, 20);

    // Header with embedded SVG logo
    GtkWidget *header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_halign(header, GTK_ALIGN_CENTER);

    GBytes *svg_bytes = g_bytes_new_static(logo_svg, sizeof(logo_svg));
    GInputStream *stream = g_memory_input_stream_new_from_bytes(svg_bytes);
    // Rasterize at 3x (288px) so the logo stays sharp on HiDPI/fractional-scaled displays.
    GdkPixbuf *pix = gdk_pixbuf_new_from_stream_at_scale(stream, 288, 288, TRUE, NULL, NULL);
    g_object_unref(stream);
    g_bytes_unref(svg_bytes);

    if (pix) {
        cairo_surface_t *surface = gdk_cairo_surface_create_from_pixbuf(pix, 3, NULL);
        GtkWidget *img = gtk_image_new_from_surface(surface);
        gtk_container_add(GTK_CONTAINER(header), img);
        cairo_surface_destroy(surface);
        g_object_unref(pix);
    }

    GtkWidget *title = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(title), "<span size='x-large' weight='bold'>ProofClick</span>");
    gtk_container_add(GTK_CONTAINER(header), title);

    GtkWidget *sub = gtk_label_new("Hear when your clipboard text changes");
    gtk_style_context_add_class(gtk_widget_get_style_context(sub), GTK_STYLE_CLASS_DIM_LABEL);
    gtk_container_add(GTK_CONTAINER(header), sub);

    st->status_label = gtk_label_new(NULL);
    gtk_container_add(GTK_CONTAINER(header), st->status_label);
    gtk_container_add(GTK_CONTAINER(root), header);

    // Card frame with controls
    GtkWidget *card = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(card), GTK_SELECTION_NONE);

    st->toggle_switch = gtk_switch_new();
    g_signal_connect(st->toggle_switch, "state-set", G_CALLBACK(on_toggle_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Clipboard Snap", "Click when clipboard text changes", st->toggle_switch));

    st->sound_dropdown = gtk_combo_box_text_new();
    for (guint i = 0; i < G_N_ELEMENTS(SOUND_LABELS); i++)
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st->sound_dropdown), SOUND_LABELS[i]);
    gtk_combo_box_set_active(GTK_COMBO_BOX(st->sound_dropdown), st->sound_idx);
    g_signal_connect(st->sound_dropdown, "changed", G_CALLBACK(on_sound_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Click Sound", "Choose a preset", st->sound_dropdown));

    GtkWidget *test_btn = gtk_button_new_with_label("Play");
    g_signal_connect(test_btn, "clicked", G_CALLBACK(on_test_snap), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Test Sound", "Check notification volume", test_btn));

    st->autostart_switch = gtk_switch_new();
    gtk_switch_set_active(GTK_SWITCH(st->autostart_switch), is_autostart_enabled());
    g_signal_connect(st->autostart_switch, "state-set", G_CALLBACK(on_autostart_changed), st);
    gtk_container_add(GTK_CONTAINER(card),
                        make_row("Start at Login", "Auto-start background watcher", st->autostart_switch));

    gtk_container_add(GTK_CONTAINER(root), card);

    GtkWidget *footer = gtk_label_new(
        "Close this window to leave the watcher running.");
    gtk_label_set_line_wrap(GTK_LABEL(footer), TRUE);
    gtk_label_set_justify(GTK_LABEL(footer), GTK_JUSTIFY_CENTER);
    gtk_style_context_add_class(gtk_widget_get_style_context(footer), GTK_STYLE_CLASS_DIM_LABEL);
    gtk_container_add(GTK_CONTAINER(root), footer);

    gtk_container_add(GTK_CONTAINER(win), root);

    st->updating_ui = true;
    bool started = start_daemon(st);
    gtk_switch_set_active(GTK_SWITCH(st->toggle_switch), started);
    st->updating_ui = false;

    gtk_widget_show_all(win);
    gtk_window_present(GTK_WINDOW(win));
}

static int on_command_line(GApplication *app, GApplicationCommandLine *cmd, gpointer data)
{
    AppState *st = data;
    int argc;
    g_auto(GStrv) argv = g_application_command_line_get_arguments(cmd, &argc);
    if (argc == 1 && GTK_IS_APPLICATION(app)) {
        g_application_activate(app);
        return 0;
    }
    bool start = argc == 2 && !strcmp(argv[1], "--start-watcher");
    if (!start && !(argc == 2 && !strcmp(argv[1], "--stop-watcher"))) {
        g_application_command_line_printerr(cmd,
            "Usage: proofclick-ui [--start-watcher|--stop-watcher]\n");
        return 2;
    }

    // Forward launcher actions to the panel if it already owns the watcher.
    if (st->window) {
        gtk_switch_set_active(GTK_SWITCH(st->toggle_switch), start);
        return (st->daemon_pid > 0) == start ? 0 : 1;
    }
    if (start)
        return start_daemon(st) ? 0 : 1;
    st->daemon_pid = read_running_pid();
    if (st->daemon_pid)
        stop_daemon(st);
    return 0;
}

int main(int argc, char **argv)
{
    AppState st = {.sound_fds = {-1, -1, -1}};
    st.sound_idx = load_saved_sound();
    const char *id = "io.github.kartikeyakotkar.proofclick";
    GApplicationFlags flags = G_APPLICATION_HANDLES_COMMAND_LINE;
    GApplication *app;
    if (argc == 2 && (!strcmp(argv[1], "--start-watcher") ||
                      !strcmp(argv[1], "--stop-watcher"))) {
        // A launcher action needs no GTK initialization or display connection.
        app = g_application_new(id, flags);
    } else {
        app = G_APPLICATION(gtk_application_new(id, flags));
        g_signal_connect(app, "activate", G_CALLBACK(on_activate), &st);
    }
    g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), &st);
    int status = g_application_run(app, argc, argv);
    g_object_unref(app);

    // Keep the lightweight headless daemon running if enabled; only clean up audio/fds.
    if (st.audio)
        ca_context_destroy(st.audio);
    for (int i = 0; i < 3; i++) {
        if (st.sound_fds[i] >= 0)
            close(st.sound_fds[i]);
    }
    return status;
}
