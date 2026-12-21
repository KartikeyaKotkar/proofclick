#pragma once

#include <gio/gio.h>
#include <stdbool.h>

#define APP_ID "io.github.kartikeyakotkar.proofclick"

typedef struct {
    GApplication *app;
    GPid daemon_pid, preview_pid;
    guint child_watch;
    int sound_idx;
    bool open, failed, autostart;
    enum { OK, SAVE_ERROR, AUDIO_ERROR } error;
} AppState;

bool set_watching(AppState *st, bool active);
void set_autostart(AppState *st, bool active);
void select_sound(AppState *st, int index);
void preview(AppState *st);

// The compact and GTK front ends use the same settings and launcher commands.
GApplication *panel_application(void);
void panel_present(AppState *st);
void panel_refresh(AppState *st);
