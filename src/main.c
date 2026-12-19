#include "proofclick.h"
#include <canberra.h>
#include <limits.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

static ca_context *audio;
static char sound[PATH_MAX];

void play_snap(void)
{
    int rc = ca_context_play(audio, 0, CA_PROP_MEDIA_FILENAME, sound, NULL);
    if (rc < 0 && rc != CA_ERROR_DISABLED)
        fprintf(stderr, "proofclick: playback failed: %s\n", ca_strerror(rc));
}

static int locate_sound(void)
{
    // The build tree and installed prefix use the same bin/ and share/ layout.
    ssize_t n = readlink("/proc/self/exe", sound, sizeof sound);
    if (n < 0 || (size_t)n >= sizeof sound)
        return -1;
    sound[n] = '\0';
    char *slash = strrchr(sound, '/');
    const char suffix[] = "/../share/proofclick/snap.wav";
    if (!slash || (size_t)(slash - sound) + sizeof suffix > sizeof sound)
        return -1;
    memcpy(slash, suffix, sizeof suffix);
    return access(sound, R_OK);
}

int main(int argc, char **argv)
{
    if (argc != 1) {
        if (argc == 2 && !strcmp(argv[1], "--help")) {
            puts("Usage: proofclick\nPlay a snap when Wayland clipboard text changes. Ctrl+C stops watching.");
            return 0;
        }
        fputs("Usage: proofclick [--help]\n", stderr);
        return 2;
    }
    if (prctl(PR_SET_DUMPABLE, 0) < 0 || sodium_init() < 0) {
        fputs("proofclick: cannot initialize private clipboard processing.\n", stderr);
        return 1;
    }
    if (locate_sound() < 0) {
        fputs("proofclick: missing share/proofclick/snap.wav. Reinstall ProofClick.\n", stderr);
        return 1;
    }
    int rc = ca_context_create(&audio);
    if (rc < 0) {
        fprintf(stderr, "proofclick: audio initialization failed: %s\n", ca_strerror(rc));
        return 1;
    }
    ca_context_change_props(audio, CA_PROP_APPLICATION_NAME, "ProofClick", NULL);
    int status = watch_clipboard();
    ca_context_destroy(audio);
    return status;
}
