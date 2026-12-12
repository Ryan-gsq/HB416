#pragma once
#include "keys.h"
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
static int channel = -1, clonefd = -1;
// Echo the focused window generation. The Java receiver discards stale packets.
static unsigned char window_id;
static int focus;
static Settings prefs;
static const char *apk;
static pid_t child = -1;
static bool fractional, targeted = true;
static ScrollMode scroll_mode(void) {
    if (focus == 1 || (focus == 2 && prefs.selected && prefs.enabled))
        return REMOTE_WHEEL;
    return fractional && channel >= 0 ? LOCAL_SMOOTH : LOCAL_WHEEL;
}
static void send_packet(const unsigned char packet[4]) {
    if (send(channel, packet, 4, MSG_NOSIGNAL | MSG_DONTWAIT) != 4)
        failed = true;
}
// Scan zero is reserved for releasing the current route. The Android sender
// owns remote press/repeat/release state. Locally only the B1 alias is virtual.
static void local_command(bool down) {
    Report r = {.count = 0};
    add(&r, EV_KEY, KEY_LEFTMETA, down);
    submit(clonefd, &r);
}
static bool native_cmd, mapped_by_us;
static void start_router(void) {
    if (!apk)
        return;
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) < 0)
        return;
    child = fork();
    if (!child) {
        setpgid(0, 0);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        dup2(pair[1], 0);
        dup2(pair[1], 1);
        setenv("CLASSPATH", apk, 1);
        execl("/system/bin/app_process", "app_process", "/system/bin",
              "local.hb416.settings.Router", NULL);
        _exit(127);
    }
    close(pair[1]);
    if (child < 0) {
        close(pair[0]);
        return;
    }
    channel = pair[0];
}
static bool grabbed, pending;
static CommandKey command;
// Change only this connection's keyboard table. Do not write the firmware.
static bool map_b1(int fd, bool enable) {
    if (fd < 0)
        return false;
    struct input_id id;
    if (ioctl(fd, EVIOCGID, &id) < 0 || id.bustype != BUS_BLUETOOTH || id.vendor != 0xcd26 ||
        id.product != 0x10a5)
        return false;
    unsigned scan = 0x000700b1;
    struct input_keymap_entry entry = {.len = sizeof scan};
    memcpy(entry.scancode, &scan, sizeof scan);
    if (ioctl(fd, EVIOCGKEYCODE_V2, &entry) < 0)
        return false;
    if (entry.keycode != KEY_UNKNOWN && entry.keycode != KEY_LEFTMETA)
        return false;
    unsigned target = enable ? KEY_LEFTMETA : KEY_UNKNOWN;
    if (entry.keycode != target) {
        entry.keycode = target;
        if (ioctl(fd, EVIOCSKEYCODE_V2, &entry) < 0)
            return false;
        mapped_by_us = true;
        if (ioctl(fd, EVIOCGKEYCODE_V2, &entry) < 0 || entry.keycode != target)
            return false;
    }
    if (!enable)
        mapped_by_us = false;
    return true;
}
static void sync_mapping(int kb) {
    if (kb < 0)
        return;
    if (!opt.cmd) {
        native_cmd = false;
        puts(!mapped_by_us || map_b1(kb, false) ? "HB:disabled" : "HB:restore-error");
        return;
    }
    native_cmd = map_b1(kb, true);
    if (!native_cmd && clonefd < 0)
        clonefd = create_device(COMMAND);
    puts(native_cmd ? "HB:native" : clonefd >= 0 ? "HB:emulated" : "HB:map-error");
}

static bool filtering(void) { return targeted && prefs.selected && prefs.enabled && focus; }
static void release_keyboard(int kb) {
    if (grabbed) {
        send_packet((unsigned char[]){window_id, 0, 0, 0});
        if (kb >= 0 && ioctl(kb, EVIOCGRAB, 0) < 0)
            failed = true;
        puts("HB:focus 0");
    } else if (command.extra && clonefd >= 0)
        local_command(false);
    grabbed = pending = false;
    command = (CommandKey){0};
}
// Reconcile the desired route without touching an existing key press when
// unrelated preferences (e.g. scroll speed) change.
static void sync_keyboard(int kb) {
    prefs.selected = selected(foreground);
    if (!filtering() || channel < 0 || kb < 0) {
        if (pending || grabbed)
            release_keyboard(kb);
        return;
    }
    if (grabbed)
        return;
    unsigned char bits[(KEY_CNT + 7) / 8];
    if (ioctl(kb, EVIOCGKEY(sizeof bits), bits) < 0)
        return;
    for (size_t i = 0; i < sizeof bits; i++)
        if (bits[i]) {
            pending = true;
            return;
        }
    pending = false;
    if (ioctl(kb, EVIOCGRAB, 1) < 0) {
        perror("keyboard grab");
        return;
    }
    grabbed = true;
    printf("HB:focus 1 %s\n", foreground);
}
static void window_changed(int kb, const char *line) {
    if (!strcmp(line, "K 0")) {
        targeted = false;
        sync_keyboard(kb);
        return;
    }
    if (line[0] == 'S') {
        fractional = !strcmp(line, "S 1");
        return;
    }
    if (line[0] == 'D') {
        int r, w, h;
        if (sscanf(line, "D %d %d %d", &r, &w, &h) == 3 && r >= 0 && r <= 3 && w > 0 && h > 0) {
            rotation = r;
            screenWidth = w;
            screenHeight = h;
        }
        return;
    }
    char *end;
    unsigned long generation = strtoul(line, &end, 10);
    if (end == line || generation > 255 || *end != ' ' || end[1] < '0' || end[1] > '2' ||
        end[2] != ':' || strlen(end + 3) >= sizeof foreground)
        return;
    release_keyboard(kb);
    window_id = generation;
    focus = end[1] - '0';
    strcpy(foreground, end + 3);
    sync_keyboard(kb);
}
static void stop_router(int kb) {
    release_keyboard(kb);
    if (mapped_by_us)
        map_b1(kb, false);
    native_cmd = mapped_by_us = fractional = false;
    targeted = true;
    foreground[0] = 0;
    focus = 0;
    if (channel >= 0) {
        // Give the sender a bounded chance to finish the last key-ups before shutdown.
        shutdown(channel, SHUT_WR);
        struct pollfd peer = {channel, 0, 0};
        poll(&peer, 1, 200);
        close(channel);
    }
    if (clonefd >= 0)
        close(clonefd);
    if (child > 0) {
        kill(-child, SIGTERM);
        kill(child, SIGTERM);
        waitpid(child, NULL, 0);
    }
    child = channel = clonefd = -1;
}

static void keyboard_event(struct input_event e) {
    if (e.type == EV_MSC && e.code == MSC_SCAN) {
        command.scan = e.value;
        return;
    }
    if (e.type == EV_SYN)
        command.scan = 0;
    if (e.type != EV_KEY)
        return;
    if (!grabbed && (clonefd < 0 || native_cmd))
        return;
    bool extra = command.scan == 0x700b1;

    // Outside filtered apps, Android already receives every key except this unknown usage.
    if (!grabbed &&
        (!opt.cmd || (!extra && !(command.extra && command.mapped == e.code && !command.scan)))) {
        command.scan = 0;
        return;
    }
    int code = translate(&command, e.code, e.value);
    if (code <= 0 || code >= KEY_CNT || e.value < 0 || e.value > 2)
        return;
    if (grabbed)
        send_packet((unsigned char[]){window_id, code >> 8, code, e.value});
    else if (code == KEY_LEFTMETA)
        local_command(e.value);
}
