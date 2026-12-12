#pragma once
#include "keys.h"
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
static int channel = -1, clonefd = -1;
// Echo the focused window generation. The Java receiver discards stale packets.
static unsigned char window_id;
static int focus;
static Keyboard keys;
static Settings prefs;
static const char *apk;
static pid_t child = -1;
static bool fractional;
static ScrollMode scroll_mode(void) {
    if (focus == 1 || (focus == 2 && prefs.selected && prefs.enabled))
        return REMOTE_WHEEL;
    return fractional && channel >= 0 ? LOCAL_SMOOTH : LOCAL_WHEEL;
}
static void send_packet(const unsigned char packet[4]) {
    if (send(channel, packet, 4, MSG_NOSIGNAL | MSG_DONTWAIT) != 4)
        failed = true;
}
static void output(enum Route to, int code, int value) {
    if (to == LOCAL) {
        send_ev(clonefd, EV_KEY, code, value);
        sync_ev(clonefd);
    } else if (to == REMOTE) {
        unsigned char msg[] = {window_id, (unsigned char)(code >> 8), (unsigned char)code,
                               (unsigned char)value};
        send_packet(msg);
    }
}
static void swipe(int index) {
    const char *cmd = actions[prefs.swipe[index]].cmd;
    if (cmd[0] == '@') {
        if (focus != 1 || channel < 0)
            return;
        int combo[4], n = sscanf(cmd + 1, "%d %d %d %d", combo, combo + 1, combo + 2, combo + 3);
        for (int i = 0; i < n; i++)
            if (!keys.dest[combo[i]])
                output(REMOTE, combo[i], 1);
        while (n > 0) {
            int code = combo[--n];
            if (!keys.dest[code])
                output(REMOTE, code, 0);
        }
    } else if (*cmd != '-')
        system(cmd);
}
static int keyboard_clone(int kb) {
    unsigned char bits[(KEY_CNT + 7) / 8] = {0};
    if (ioctl(kb, EVIOCGBIT(EV_KEY, sizeof bits), bits) < 0)
        return -1;
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    struct uinput_user_dev u = {.id = {BUS_VIRTUAL, 0x1209, 0x4163, 1}, .name = "HB416 Keys"};
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0)
        goto err;
    for (int i = 1; i < KEY_CNT; i++)
        if ((bits[i / 8] & (1u << (i % 8))) && ioctl(fd, UI_SET_KEYBIT, i) < 0)
            goto err;
    if (ioctl(fd, UI_SET_KEYBIT, KEY_LEFTMETA) < 0)
        goto err;
    if (write(fd, &u, sizeof u) != sizeof u || ioctl(fd, UI_DEV_CREATE) < 0)
        goto err;
    return fd;
err:
    close(fd);
    return -1;
}
static bool native_cmd;
static void start_router(int kb) {
    if (kb < 0 || !apk)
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
        if (ioctl(fd, EVIOCGKEYCODE_V2, &entry) < 0 || entry.keycode != target)
            return false;
    }
    return true;
}
static void sync_mapping(int kb) {
    if (kb < 0)
        return;
    bool ok = map_b1(kb, opt.cmd);
    native_cmd = ok && opt.cmd;
    if (!native_cmd && opt.cmd && clonefd < 0 && channel >= 0)
        clonefd = keyboard_clone(kb);
    puts(native_cmd ? "HB:native" : opt.cmd ? "HB:emulated" : "HB:disabled");
}

static bool filtering(void) { return prefs.selected && prefs.enabled && focus; }
static void status_focus(void) {
    printf("HB:focus %d %s\n", grabbed && filtering(), foreground[0] ? foreground : "—");
}

static void release_keyboard(int kb) {
    release_keys(&keys);
    if (grabbed)
        ioctl(kb, EVIOCGRAB, 0);
    grabbed = pending = false;
    command = (CommandKey){0};
}
static void change_focus(int kb, int next) {
    release_keyboard(kb);
    focus = next;
    prefs = load_settings();
    status_focus();
    if (!filtering() || channel < 0 || kb < 0)
        return;
    unsigned char bits[(KEY_CNT + 7) / 8] = {0};
    if (ioctl(kb, EVIOCGKEY(sizeof bits), bits) < 0)
        return;
    for (size_t i = 0; i < sizeof bits; i++)
        if (bits[i]) {
            pending = true;
            return;
        }
    if (ioctl(kb, EVIOCGRAB, 1) < 0) {
        perror("keyboard grab");
        return;
    }
    grabbed = true;
    status_focus();
}
static void window_changed(int kb, const char *line) {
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
    unsigned generation;
    int kind, offset = 0;
    if (sscanf(line, "%u %d:%n", &generation, &kind, &offset) != 2 || !offset || generation > 255 ||
        kind < 0 || kind > 2 || strlen(line + offset) >= sizeof foreground)
        return;
    // Flush old key-ups under the old generation before accepting any new events.
    strcpy(foreground, line + offset);
    change_focus(kb, kind);
    window_id = generation;
}
static void stop_router(int kb) {
    if (native_cmd)
        map_b1(kb, false);
    native_cmd = fractional = false;
    release_keyboard(kb);
    foreground[0] = 0;
    focus = 0;
    if (channel >= 0)
        close(channel);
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
    route(&keys, grabbed ? REMOTE : LOCAL, code, e.value);
}
