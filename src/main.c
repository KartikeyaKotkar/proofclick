#include "proofclick.h"
#include <canberra.h>
#include <errno.h>
#include <sys/mman.h>
#include <sodium.h>
#include <stdio.h>
#include <string.h>
#include <sys/prctl.h>
#include <unistd.h>

static ca_context *audio;
static char sound[32];
static const unsigned char snap[] = {
#include "snap.inc"
};

void play_snap(void)
{
    int rc = ca_context_play(audio, 0, CA_PROP_MEDIA_FILENAME, sound, NULL);
    if (rc < 0 && rc != CA_ERROR_DISABLED)
        fprintf(stderr, "proofclick: playback failed: %s\n", ca_strerror(rc));
}

// libcanberra opens a filename for each playback. Keep the bundled WAV in RAM.
static int open_sound(void)
{
    int fd = memfd_create("proofclick.wav", MFD_CLOEXEC);
    if (fd < 0)
        return -1;
    size_t offset = 0;
    while (offset < sizeof snap) {
        ssize_t n = write(fd, snap + offset, sizeof snap - offset);
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            close(fd);
            return -1;
        }
        offset += (size_t)n;
    }
    snprintf(sound, sizeof sound, "/proc/self/fd/%d", fd);
    return fd;
}

int main(int argc, char **argv)
{
#ifdef PORTABLE
    if (argc == 2 && !strcmp(argv[1], "--license")) {
        static const unsigned char notices[] = {
#include "notices.inc"
        };
        return fwrite(notices, 1, sizeof notices, stdout) == sizeof notices ? 0 : 1;
    }
#endif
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
    int fd = open_sound();
    if (fd < 0) {
        fputs("proofclick: cannot load the embedded snap into memory.\n", stderr);
        return 1;
    }
    int rc = ca_context_create(&audio);
    if (rc < 0) {
        close(fd);
        fprintf(stderr, "proofclick: audio initialization failed: %s\n", ca_strerror(rc));
        return 1;
    }
    ca_context_change_props(audio, CA_PROP_APPLICATION_NAME, "ProofClick", NULL);
    int status = watch_clipboard();
    ca_context_destroy(audio);
    close(fd);
    return status;
}
