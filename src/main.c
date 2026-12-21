#include "proofclick.h"
#include <canberra.h>
#include <errno.h>
#include <signal.h>
#include <semaphore.h>
#include <time.h>
#include <sodium.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <unistd.h>

static ca_context *audio;
static char sound[4096];
static volatile sig_atomic_t muted;

static const unsigned char snap_wav[] = {
#include "snap.inc"
};
static const unsigned char thock_wav[] = {
#include "thock.inc"
};
static const unsigned char pop_wav[] = {
#include "pop.inc"
};

static void on_sigusr1(int sig)
{
    (void)sig;
    muted = !muted;
}

void play_snap(void)
{
    if (muted)
        return;
    int rc = ca_context_play(audio, 0, CA_PROP_MEDIA_FILENAME, sound, NULL);
    if (rc < 0 && rc != CA_ERROR_DISABLED)
        fprintf(stderr, "proofclick: playback failed: %s\n", ca_strerror(rc));
}

// libcanberra opens a filename for each playback. Keep bundled WAVs in RAM.
static int open_sound_mem(const unsigned char *data, size_t len)
{
    int fd = memfd_create("proofclick.wav", MFD_CLOEXEC);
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
    snprintf(sound, sizeof sound, "/proc/self/fd/%d", fd);
    return fd;
}

// A one-shot preview never connects to the clipboard. libcanberra calls
// the completion hook from its audio thread, potentially before play returns.
static sem_t finished;
static int playback_result;

static void complete(ca_context *ctx, uint32_t id, int result, void *data)
{
    (void)ctx;
    (void)id;
    (void)data;
    playback_result = result;
    sem_post(&finished);
}

static int play_once(void)
{
    ca_proplist *props;
    if (sem_init(&finished, 0, 0) < 0 || ca_proplist_create(&props) < 0)
        return 1;
    int rc = ca_proplist_sets(props, CA_PROP_MEDIA_FILENAME, sound);
    if (rc >= 0)
        rc = ca_context_play_full(audio, 1, props, complete, NULL);
    ca_proplist_destroy(props);
    if (rc < 0)
        return 1;
    struct timespec deadline;
    if (clock_gettime(CLOCK_REALTIME, &deadline) < 0)
        return 1;
    deadline.tv_sec += 5;
    while (sem_timedwait(&finished, &deadline) < 0)
        if (errno != EINTR)
            return 1;
    return playback_result < 0;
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
    bool preview = false;
    const char *sound_arg = "snap";
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help")) {
            puts("Usage: proofclick [--preview] [--sound snap|thock|pop|PATH]\n"
                 "Play a click when clipboard text changes. Send SIGUSR1 to toggle mute.");
            return 0;
        }
        if (!strcmp(argv[i], "--preview")) {
            preview = true;
        } else if (!strcmp(argv[i], "--sound") && i + 1 < argc) {
            sound_arg = argv[++i];
        } else {
            fputs("Usage: proofclick [--preview] [--sound snap|thock|pop|PATH] [--help]\n", stderr);
            return 2;
        }
    }

    if (prctl(PR_SET_DUMPABLE, 0) < 0 || sodium_init() < 0) {
        fputs("proofclick: cannot initialize private clipboard processing.\n", stderr);
        return 1;
    }

    int fd = -1;
    if (!strcmp(sound_arg, "snap")) {
        fd = open_sound_mem(snap_wav, sizeof snap_wav);
    } else if (!strcmp(sound_arg, "thock")) {
        fd = open_sound_mem(thock_wav, sizeof thock_wav);
    } else if (!strcmp(sound_arg, "pop")) {
        fd = open_sound_mem(pop_wav, sizeof pop_wav);
    } else {
        if (access(sound_arg, R_OK) != 0 || strlen(sound_arg) >= sizeof sound) {
            fprintf(stderr, "proofclick: cannot read sound file: %s\n", sound_arg);
            return 1;
        }
        snprintf(sound, sizeof sound, "%s", sound_arg);
    }

    if (fd < 0 && sound[0] != '/') {
        // Custom relative path is allowed if readable.
        if (!strcmp(sound_arg, "snap") || !strcmp(sound_arg, "thock") || !strcmp(sound_arg, "pop")) {
            fputs("proofclick: cannot load the embedded sound into memory.\n", stderr);
            return 1;
        }
    }

    struct sigaction sa = {.sa_handler = on_sigusr1, .sa_flags = SA_RESTART};
    sigemptyset(&sa.sa_mask);
    sigaction(SIGUSR1, &sa, NULL);

    int rc = ca_context_create(&audio);
    if (rc < 0) {
        if (fd >= 0)
            close(fd);
        fprintf(stderr, "proofclick: audio initialization failed: %s\n", ca_strerror(rc));
        return 1;
    }
    ca_context_change_props(audio, CA_PROP_APPLICATION_NAME, "ProofClick", NULL);

    int status = preview ? play_once() : watch_wayland_clipboard();
    if (status == -2)
        status = watch_x11_clipboard();

    ca_context_destroy(audio);
    if (fd >= 0)
        close(fd);
    return status;
}
