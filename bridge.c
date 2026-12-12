#include <linux/uinput.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>

#include "gesture.h"
#include <assert.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static volatile sig_atomic_t stop;
static void onexit(int sig) {
    (void)sig;
    stop = 1;
}
static double millis(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec * 1000. + ts.tv_nsec / 1e6;
}
static int mouse = -1, touch = -1;
static bool failed, pinching;
// One uinput write per complete report, including SYN_REPORT. A two-slot
// touchdown is the largest report: BTN_TOUCH + 2 * (slot, id, x, y) + SYN.
typedef struct {
    struct input_event ev[10];
    size_t count;
} Report;
static void add(Report *r, int type, int code, int value) {
    assert(r->count < sizeof r->ev / sizeof *r->ev);
    r->ev[r->count++] = (struct input_event){.type = type, .code = code, .value = value};
}
static void submit(int fd, Report *r) {
    add(r, EV_SYN, SYN_REPORT, 0);
    for (size_t sent = 0; sent < r->count;) {
        ssize_t bytes = write(fd, r->ev + sent, (r->count - sent) * sizeof *r->ev);
        if (bytes < 0 && errno == EINTR)
            continue;
        if (bytes <= 0 || bytes % sizeof *r->ev) {
            failed = true;
            return;
        }
        sent += bytes / sizeof *r->ev;
    }
}
enum VirtualDevice { MOUSE, PINCH, COMMAND };
static int create_device(enum VirtualDevice kind) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    const char *names[] = {"Mouse", "Pinch", "Keys"};
    struct uinput_user_dev u = {.id = {BUS_VIRTUAL, 0x1209, 0x4161 + kind, 1}};
    snprintf(u.name, sizeof u.name, "HB416 %s", names[kind]);
#define ENABLE(item, code) if (ioctl(fd, UI_SET_##item##BIT, code) < 0) goto error
    ENABLE(EV, EV_KEY);
    if (kind == PINCH) {
        ENABLE(PROP, INPUT_PROP_DIRECT);
        ENABLE(KEY, BTN_TOUCH);
        ENABLE(EV, EV_ABS);
        int axes[] = {ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y};
        for (int i = 0; i < 4; i++) {
            ENABLE(ABS, axes[i]);
            u.absmax[axes[i]] = i == 0 ? 1 : 32767;
        }
    } else if (kind == COMMAND) {
        // Fallback emits only the B1 alias; KEY_A makes Android classify it as a keyboard.
        ENABLE(KEY, KEY_A);
        ENABLE(KEY, KEY_LEFTMETA);
    } else {
        ENABLE(KEY, BTN_LEFT);
        ENABLE(KEY, BTN_RIGHT);
        ENABLE(EV, EV_REL);
        ENABLE(REL, REL_X);
        ENABLE(REL, REL_Y);
        ENABLE(REL, REL_WHEEL);
        ENABLE(REL, REL_HWHEEL);
    }
#undef ENABLE
    if (write(fd, &u, sizeof u) == sizeof u && !ioctl(fd, UI_DEV_CREATE))
        return fd;
error:
    close(fd);
    return -1;
}
static int rotation = 0, screenWidth = 1080, screenHeight = 2400;
void pinch(double scale, Point offset) {
    // The multitouch device uses natural display coordinates. Undo Android's
    // display rotation, then clamp the pair as a unit to preserve its spacing.
    double unit = 32768. * fmin(screenWidth, screenHeight) / 64.;
    double x = offset.x * unit / screenWidth, y = offset.y * unit / screenHeight;
    if (rotation & 1) {
        double tmp = x;
        x = -y;
        y = tmp;
    }
    if (rotation >= 2) {
        x = -x;
        y = -y;
    }
    double radius = 4500 * scale;
    int cx = 16384 + fmax(radius - 16000, fmin(16000 - radius, x));
    int cy = 16384 + fmax(-16000, fmin(16000, y));
    Report r = {.count = 0};
    bool active = scale > 0;
    if (active != pinching)
        add(&r, EV_KEY, BTN_TOUCH, active);
    for (int i = 0; i < 2; i++) {
        add(&r, EV_ABS, ABS_MT_SLOT, i);
        if (active != pinching)
            add(&r, EV_ABS, ABS_MT_TRACKING_ID, active ? i + 1 : -1);
        if (active) {
            add(&r, EV_ABS, ABS_MT_POSITION_X, cx + (i ? 1 : -1) * radius);
            add(&r, EV_ABS, ABS_MT_POSITION_Y, cy);
        }
    }
    pinching = active;
    submit(touch, &r);
}
#include "router.h"
void emit(Action a, double x, double y) {
    Report r = {.count = 0};
    switch (a) {
    case LEFT:
    case RIGHT:
        add(&r, EV_KEY, a == LEFT ? BTN_LEFT : BTN_RIGHT, x);
        break;
    case FINE_WHEEL:
        send_packet((unsigned char[]){window_id, 0xff, (int)x, (int)y});
        return;
    case WHEEL:
    case MOVE:
        if (x)
            add(&r, EV_REL, a == MOVE ? REL_X : REL_HWHEEL, x);
        if (y)
            add(&r, EV_REL, a == MOVE ? REL_Y : REL_WHEEL, y);
        break;
    case HOME:
    case RECENTS:
    case PREV:
    case NEXT:
        if (channel >= 0)
            send_packet((unsigned char[]){window_id, 0xfe, prefs.swipe[a - HOME], 0});
        return;
    }
    submit(mouse, &r);
}
#define HAS(bits, i) ((bits)[(i) / 8] & (1u << ((i) % 8)))
typedef struct {
    int fd, slot, base;
    unsigned active, previous;
    bool monotonic;
    struct input_absinfo x, y;
    struct {
        int x, y, id;
        bool palm;
    } slotdata[32];
    bool click;
} Device;
static bool axis(int fd, int code, struct input_absinfo *a) {
    return ioctl(fd, EVIOCGABS(code), a) == 0 && a->maximum > a->minimum;
}
static int discover(Device *d, int *keyboard, bool inspect) {
    int matched = 0;
    if (d)
        d->fd = -1;
    *keyboard = -1;
    DIR *dir = opendir("/dev/input");
    if (!dir)
        return 0;
    for (struct dirent *entry; (entry = readdir(dir));) {
        const char *path = entry->d_name;
        if (strncmp(path, "event", 5))
            continue;
        char name[256] = {0};
        int fd = openat(dirfd(dir), path, O_RDONLY | O_NONBLOCK | O_CLOEXEC | O_NOFOLLOW);
        if (fd < 0)
            continue;
        struct input_id id = {0};
        ioctl(fd, EVIOCGNAME(sizeof name - 1), name);
        if (ioctl(fd, EVIOCGID, &id) < 0 || id.bustype != BUS_BLUETOOTH ||
            !((id.vendor == 0xcd26 && id.product == 0x10a5) || strcasestr(name, "HB416"))) {
            close(fd);
            continue;
        }
        matched++;
        unsigned char keys[(KEY_CNT + 7) / 8] = {0};
        struct input_absinfo slots = {0}, x = {0}, y = {0};
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof keys), keys) < 0) {
            close(fd);
            continue;
        }
        bool kb = HAS(keys, KEY_A) && HAS(keys, KEY_SPACE);
        bool mt = axis(fd, ABS_MT_SLOT, &slots) && slots.minimum >= 0 &&
                  slots.maximum - slots.minimum < 32 && axis(fd, ABS_MT_POSITION_X, &x) &&
                  axis(fd, ABS_MT_POSITION_Y, &y);
        if (inspect)
            fprintf(stderr, "/dev/input/%s %s %04x:%04x keyboard=%d MT-B=%d slots=%d X=%d..%d Y=%d..%d\n", path,
                name, id.vendor, id.product, kb, mt, mt ? slots.maximum - slots.minimum + 1 : 0,
                x.minimum, x.maximum, y.minimum, y.maximum);
        if (d && !inspect && mt && !kb && !HAS(keys, KEY_ENTER) && d->fd < 0) {
            int clockId = CLOCK_MONOTONIC;
            *d = (Device){.fd = fd,
                          .monotonic = ioctl(fd, EVIOCSCLOCKID, &clockId) == 0,
                          .base = slots.minimum,
                          .x = x,
                          .y = y,
                          .slot = slots.value - slots.minimum};
        } else if (!inspect && kb && !mt && *keyboard < 0) {
            // Exclude the separate Consumer Control node.
            *keyboard = fd;
        } else
            close(fd);
    }
    closedir(dir);
    return matched;
}
static void slot_data(Device *d, Pad *s, int i, int code, int value) {
    switch (code) {
    case ABS_MT_TRACKING_ID:
        if (value < 0) {
            d->active &= ~(1u << i);
            d->slotdata[i].palm = false;
        } else {
            if ((d->previous & (1u << i)) && d->slotdata[i].id != value)
                end_motion(s);
            d->slotdata[i].id = value;
            d->active |= 1u << i;
        }
        break;
    case ABS_MT_POSITION_X:
        d->slotdata[i].x = value;
        break;
    case ABS_MT_POSITION_Y:
        d->slotdata[i].y = value;
        break;
    case ABS_MT_TOOL_TYPE:
        d->slotdata[i].palm = value == MT_TOOL_PALM;
        break;
    }
}
// Linux omits unchanged coordinates, including after the daemon reconnects.
// Feed the initial slot snapshot through the same decoder as live input.
static void prime_slots(Device *d, Pad *s) {
    struct input_absinfo slot;
    if (!axis(d->fd, ABS_MT_SLOT, &slot))
        return;
    d->slot = slot.value - slot.minimum;
    const int axes[] = {ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID};
    for (size_t j = 0; j < COUNT(axes); j++) {
        int32_t values[1 + COUNT(d->slotdata)] = {axes[j]};
        if (ioctl(d->fd, EVIOCGMTSLOTS(sizeof values), values) == 0)
            for (int i = 0; i <= slot.maximum - slot.minimum && i < (int)COUNT(d->slotdata); i++)
                slot_data(d, s, i, axes[j], values[i + 1]);
    }
    s->fingers = __builtin_popcount(d->active);
    end_motion(s);
}
static void report(Device *d, Pad *s, double now) {
    Frame f = {.click = d->click};
    for (unsigned mask = d->active; mask; mask &= mask - 1) {
        int i = __builtin_ctz(mask);
        int x = d->slotdata[i].x, y = d->slotdata[i].y;
        if (d->slotdata[i].palm || f.n >= 3 || x < d->x.minimum || x > d->x.maximum ||
            y < d->y.minimum || y > d->y.maximum) {
            f.n = 4;
            break;
        }
        f.p[f.n++] =
            (Point){((double)x - d->x.minimum) * 149. / ((double)d->x.maximum - d->x.minimum),
                    ((double)y - d->y.minimum) * 68. / ((double)d->y.maximum - d->y.minimum)};
    }
    if ((d->previous & ~d->active) && (d->active & ~d->previous))
        end_motion(s);
    d->previous = d->active;
    s->scrollMode = scroll_mode();
    if (f.n == 3 && s->fingers != 3)
        s->no_drag = !prefs.drag;
    frame(s, f, now);
}
static bool process(Device *d, Pad *s, struct input_event e) {
    if (e.type == EV_SYN) {
        if (e.code == SYN_REPORT)
            report(d, s, d->monotonic ? e.time.tv_sec * 1000. + e.time.tv_usec / 1000. : millis());
        return e.code != SYN_DROPPED;
    }
    if (e.type == EV_KEY && e.code == BTN_LEFT)
        d->click = e.value;
    if (e.type != EV_ABS)
        return true;
    if (e.code == ABS_MT_SLOT)
        d->slot = e.value < d->base ? -1 : e.value - d->base;
    int i = d->slot;
    if (i < 0 || i >= 32)
        return false;
    slot_data(d, s, i, e.code, e.value);
    return true;
}
static bool manual;
static bool control(void) {
    char buf[32];
    ssize_t n = read(0, buf, sizeof buf);
    if (n <= 0 || memchr(buf, 'q', n)) {
        stop = 1;
        return false;
    }
    if (memchr(buf, 'a', n))
        manual = true;
    prefs = load_settings();
    return true;
}
static void drain_watch(int watch) {
    char buf[4096];
    while (read(watch, buf, sizeof buf) > 0) {}
}
static void run(Device *d, int kb, int watch) {
    Pad s = {0};
    failed = false;
    pinching = false;
    mouse = create_device(MOUSE);
    touch = create_device(PINCH);
    if (mouse < 0 || touch < 0) {
        puts("HB:input-error");
        perror("create uinput");
        goto done;
    }
    start_router();
    sync_mapping(kb);
    usleep(500000);
    // Discard the events already delivered to Android while uinput initialized.
    struct input_event old[64];
    while (!stop && read(d->fd, old, sizeof old) > 0) {
    }
    if (stop)
        goto done;
    if (ioctl(d->fd, EVIOCGRAB, 1) < 0) {
        puts("HB:input-error");
        perror("EVIOCGRAB");
        goto done;
    }
    prime_slots(d, &s);
    puts("HB:online");
    struct pollfd p[] = {{kb, POLLIN, 0}, {d->fd, POLLIN, 0}, {channel, POLLIN, 0},
                         {0, POLLIN, 0}, {watch, POLLIN, 0}};
    char line[sizeof foreground + 16];
    size_t used = 0;
    while (!stop && !failed) {
        bool coasting = s.mode == IDLE && (s.speed.x || s.speed.y);
        int timeout = coasting ? 12 : kb < 0 && watch < 0 ? 5000 : -1;
        int ready = poll(p, kb < 0 ? 5 : 4, timeout);
        if (ready < 0 && errno != EINTR)
            break;
        if (ready >= 0 && kb < 0 && (p[4].revents || (watch < 0 && !ready && !coasting))) {
            if (watch >= 0)
                drain_watch(watch);
            discover(NULL, &kb, false);
            if (kb >= 0) {
                p[0].fd = kb;
                sync_mapping(kb);
                sync_keyboard(kb);
            }
        }
        if (ready <= 0) {
            coast(&s, millis());
            continue;
        }
        if (p[3].revents) {
            bool old_cmd = opt.cmd;
            if (!control())
                break;
            if (old_cmd != opt.cmd)
                release_keyboard(kb);
            if (old_cmd != opt.cmd || (!opt.cmd && mapped_by_us))
                sync_mapping(kb);
            s.speed = s.wheel = (Point){0};
            sync_keyboard(kb);
        }
        if (p[2].revents) {
            char buf[512];
            ssize_t n = read(channel, buf, sizeof buf);
            if (n <= 0) {
                puts("HB:router-error");
                failed = true;
                break;
            }
            for (ssize_t j = 0; j < n; j++) {
                if (buf[j] == '\n') {
                    line[used] = 0;
                    if (used) {
                        end_motion(&s);
                        s.speed = s.wheel = (Point){0};
                        window_changed(kb, line);
                        s.scrollMode = scroll_mode();
                    }
                    used = 0;
                } else if (used < sizeof line - 1)
                    line[used++] = buf[j];
            }
        }
        for (int i = 0; i < 2; i++) {
            if (p[i].revents & (POLLERR | POLLHUP | POLLNVAL))
                goto done;
            if (!(p[i].revents & POLLIN))
                continue;
            struct input_event events[64];
            ssize_t len = read(p[i].fd, events, sizeof events);
            if (len < 0 && errno == EAGAIN)
                continue;
            if (len <= 0)
                goto done;

            for (size_t j = 0; j < (size_t)len / sizeof *events; j++) {
                if (i == 0) {
                    if (grabbed && events[j].type == EV_SYN && events[j].code == SYN_DROPPED)
                        goto done;
                    if (!pending)
                        keyboard_event(events[j]);
                    if (events[j].type == EV_KEY && events[j].value && events[j].code < BTN_MISC &&
                        !is_modifier(events[j].code) && !command.extra)
                        typing(&s, millis());
                } else if (!process(d, &s, events[j]))
                    goto done;
            }
            if (i == 0 && pending)
                sync_keyboard(kb);
        }
    }
done:
    puts("HB:offline");
    stop_router(kb);
    end_motion(&s);
    close(d->fd);
    if (kb >= 0) close(kb);
    if (mouse >= 0) close(mouse);
    if (touch >= 0) close(touch);
}
int main(int argc, char **argv) {
    signal(SIGTERM, onexit);
    signal(SIGINT, onexit);
    if (argc == 2 && !strcmp(argv[1], "--check-output")) {
        int a = create_device(MOUSE), b = create_device(PINCH);
        fprintf(stderr, "Mouse created=%d pinch created=%d (no events sent)\n", a >= 0, b >= 0);
        return a < 0 || b < 0;
    }
    if (argc == 2 && !strcmp(argv[1], "--inspect")) {
        Device d;
        int kb;
        int n = discover(&d, &kb, true);
        printf("HB416 nodes=%d uinput=%s uid=%d\n", n,
               access("/dev/uinput", W_OK) ? "unavailable" : "writable", getuid());
        return 0;
    }
    if (argc != 4 || strcmp(argv[1], "--run") || getuid() != 0)
        return 2;
    apk = argv[2];
    config_path = argv[3];
    setvbuf(stdout, NULL, _IOLBF, 0);
    puts("HB:ready");
    prefs = load_settings();
    int watch = inotify_init1(IN_CLOEXEC | IN_NONBLOCK);
    if (watch >= 0 && inotify_add_watch(watch, "/dev/input",
                                        IN_DELETE | IN_CREATE | IN_MOVED_TO | IN_ATTRIB) < 0) {
        close(watch);
        watch = -1;
    }
    while (!stop) {
        Device d;
        int kb;
        discover(&d, &kb, false);
        if (d.fd >= 0 && (prefs.automatic || manual)) {
            run(&d, kb, watch);
            manual = false;
            if (!stop) {
                struct pollfd ctl = {0, POLLIN, 0};
                if (poll(&ctl, 1, 1500) > 0)
                    control();
            }
            continue;
        }
        if (d.fd >= 0) {
            puts("HB:waiting");
            close(d.fd);
        } else {
            manual = false;
            puts("HB:offline");
        }
        if (kb >= 0)
            close(kb);
        struct pollfd p[] = {{watch, POLLIN, 0}, {0, POLLIN, 0}};
        if (!stop && poll(p, 2, watch < 0 ? 5000 : -1) > 0) {
            if (p[1].revents && !control())
                break;
            if (p[0].revents) {
                drain_watch(watch);
                usleep(350000);
            }
        }
    }
    return 0;
}
