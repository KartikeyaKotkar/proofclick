#include <errno.h>
#include "ui.h"
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

static const char *const SOUND_NAMES[] = {"snap", "thock", "pop"};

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

static bool save_sound(int idx)
{
    char *path = sound_config_path();
    char *dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);
    bool ok = g_file_set_contents(path, SOUND_NAMES[idx], -1, NULL);
    g_free(path);
    return ok;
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

    st->failed = !WIFEXITED(wait_status) || WEXITSTATUS(wait_status) != 0;
    panel_refresh(st);
}

static bool start_daemon(AppState *st)
{
    if (st->daemon_pid > 0)
        return true;

    GPid existing = read_running_pid();
    if (existing > 0) {
        st->daemon_pid = existing;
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
        if (err)
            g_error_free(err);
        return false;
    }

    st->daemon_pid = pid;
    write_pidfile(pid);
    st->child_watch = g_child_watch_add(pid, on_daemon_exit, st);
    return true;
}

bool set_watching(AppState *st, bool active)
{
    st->error = OK;
    if (!active) {
        if (!st->daemon_pid)
            st->daemon_pid = read_running_pid();
        if (st->daemon_pid)
            stop_daemon(st);
    }
    st->failed = active && !start_daemon(st);
    panel_refresh(st);
    return !st->failed;
}

static bool write_autostart(bool active)
{
    g_autofree char *path = autostart_path();
    if (!active) {
        if (unlink(path) == 0 || errno == ENOENT)
            return true;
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
                return true;
            g_printerr("proofclick-ui: %s\n", error->message);
        }
    }
    return false;
}

void set_autostart(AppState *st, bool active)
{
    st->error = write_autostart(active) ? OK : SAVE_ERROR;
    st->autostart = is_autostart_enabled();
    panel_refresh(st);
}

static void preview_finished(GPid pid, gint status, gpointer data)
{
    AppState *st = data;
    g_spawn_close_pid(pid);
    st->preview_pid = 0;
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        st->error = AUDIO_ERROR;
        panel_refresh(st);
    }
}

void preview(AppState *st)
{
    if (st->preview_pid)
        return;
    g_autofree char *bin = find_daemon_binary();
    char *args[] = {bin, "--preview", "--sound", (char *)SOUND_NAMES[st->sound_idx], NULL};
    st->error = OK;
    if (g_spawn_async(NULL, args, NULL, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_SEARCH_PATH,
                      NULL, NULL, &st->preview_pid, NULL))
        g_child_watch_add(st->preview_pid, preview_finished, st);
    else
        st->error = AUDIO_ERROR;
    panel_refresh(st);
}

void select_sound(AppState *st, int index)
{
    if (index < 0 || index >= 3 || index == st->sound_idx)
        return;
    if (!save_sound(index)) {
        st->error = SAVE_ERROR;
        panel_refresh(st);
        return;
    }
    st->error = OK;
    st->sound_idx = index;
    if (st->daemon_pid) {
        stop_daemon(st);
        set_watching(st, true);
    } else {
        panel_refresh(st);
    }
}

static int on_command_line(GApplication *app, GApplicationCommandLine *cmd, gpointer data)
{
    (void)app;
    AppState *st = data;
    int argc;
    g_auto(GStrv) argv = g_application_command_line_get_arguments(cmd, &argc);
    if (argc == 1) {
        panel_present(st);
        return st->open ? 0 : 1;
    }
    bool start = argc == 2 && !strcmp(argv[1], "--start-watcher");
    if (!start && !(argc == 2 && !strcmp(argv[1], "--stop-watcher"))) {
        g_application_command_line_printerr(cmd,
            "Usage: proofclick-ui [--start-watcher|--stop-watcher]\n");
        return 2;
    }

    return set_watching(st, start) ? 0 : 1;
}

int main(int argc, char **argv)
{
    AppState st = {.sound_idx = load_saved_sound(), .autostart = is_autostart_enabled()};
    GApplication *app = argc == 1 ? panel_application() :
                        g_application_new(APP_ID, G_APPLICATION_HANDLES_COMMAND_LINE);
    st.app = app;
    g_signal_connect(app, "command-line", G_CALLBACK(on_command_line), &st);
    int status = g_application_run(app, argc, argv);
    g_object_unref(app);

    return status;
}
