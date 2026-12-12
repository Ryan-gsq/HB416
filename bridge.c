#include <linux/uinput.h>
#include <sys/inotify.h>
#include <sys/ioctl.h>

#include "gesture.h"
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
static void send_ev(int fd, int type, int code, int value) {
    struct input_event e = {.type = type, .code = code, .value = value};
    if (write(fd, &e, sizeof e) != sizeof e)
        failed = true;
}
static void sync_ev(int fd) { send_ev(fd, EV_SYN, SYN_REPORT, 0); }
static int create_device(bool screen) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0)
        return -1;
    struct uinput_user_dev u = {.id = {BUS_VIRTUAL, 0x1209, screen ? 0x4162 : 0x4161, 1}};
    snprintf(u.name, sizeof u.name, "HB416 %s", screen ? "Pinch" : "Mouse");
#define ENABLE(item, code)                                                                         \
    if (ioctl(fd, UI_SET_##item##BIT, code) < 0)                                                   \
    goto error
    ENABLE(EV, EV_KEY);
    if (screen) {
        ENABLE(PROP, INPUT_PROP_DIRECT);
        ENABLE(KEY, BTN_TOUCH);
        ENABLE(EV, EV_ABS);
        int axes[] = {ABS_MT_SLOT, ABS_MT_TRACKING_ID, ABS_MT_POSITION_X, ABS_MT_POSITION_Y};
        for (int i = 0; i < 4; i++) {
            ENABLE(ABS, axes[i]);
            u.absmax[axes[i]] = i == 0 ? 1 : 32767;
        }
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
    if (write(fd, &u, sizeof u) != sizeof u || ioctl(fd, UI_DEV_CREATE) < 0)
        goto error;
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
    bool active = scale > 0;
    if (active != pinching)
        send_ev(touch, EV_KEY, BTN_TOUCH, active);
    for (int i = 0; i < 2; i++) {
        send_ev(touch, EV_ABS, ABS_MT_SLOT, i);
        if (active != pinching)
            send_ev(touch, EV_ABS, ABS_MT_TRACKING_ID, active ? i + 1 : -1);
        if (active) {
            send_ev(touch, EV_ABS, ABS_MT_POSITION_X, cx + (i ? 1 : -1) * radius);
            send_ev(touch, EV_ABS, ABS_MT_POSITION_Y, cy);
        }
    }
    pinching = active;
    sync_ev(touch);
}
#include "router.h"
void emit(Action a, double x, double y) {
    switch (a) {
    case LEFT:
    case RIGHT:
        send_ev(mouse, EV_KEY, a == LEFT ? BTN_LEFT : BTN_RIGHT, x);
        break;
    case FINE_WHEEL: {
        unsigned char msg[] = {window_id, 0xff, (unsigned char)(int)x, (unsigned char)(int)y};
        send_packet(msg);
        return;
    }
    case WHEEL:
    case MOVE:
        if (x)
            send_ev(mouse, EV_REL, a == MOVE ? REL_X : REL_HWHEEL, x);
        if (y)
            send_ev(mouse, EV_REL, a == MOVE ? REL_Y : REL_WHEEL, y);
        break;
    case HOME:
    case RECENTS:
    case PREV:
    case NEXT:
        swipe(a - HOME);
        return;
    }
    sync_ev(mouse);
}
#define HAS(bits, i) ((bits)[(i) / 8] & (1u << ((i) % 8)))
typedef struct {
    int fd, slot, base;
    bool monotonic;
    struct input_absinfo x, y;
    struct {
        int x, y;
        bool active, palm;
    } slotdata[32];
    bool click;
} Device;
static bool axis(int fd, int code, struct input_absinfo *a) {
    return ioctl(fd, EVIOCGABS(code), a) == 0 && a->maximum > a->minimum;
}
static int discover(Device *d, int *keyboard, bool inspect) {
    int matched = 0;
    d->fd = *keyboard = -1;
    for (int i = 0; i < 256; i++) {
        char path[64], name[256] = {0};
        snprintf(path, sizeof path, "/dev/input/event%d", i);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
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
        fprintf(stderr, "%s %s %04x:%04x keyboard=%d MT-B=%d slots=%d X=%d..%d Y=%d..%d\n", path,
                name, id.vendor, id.product, kb, mt, mt ? slots.maximum - slots.minimum + 1 : 0,
                x.minimum, x.maximum, y.minimum, y.maximum);
        if (!inspect && mt && !kb && !HAS(keys, KEY_ENTER) && d->fd < 0) {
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
    return matched;
}
// Protocol B keeps per-slot X/Y across lifts. Linux omits unchanged axes, even
// on the first new touch after the process attached to an existing device.
static void prime_slots(Device *d, Pad *s) {
    struct input_absinfo slot;
    if (!axis(d->fd, ABS_MT_SLOT, &slot))
        return;
    d->slot = slot.value - slot.minimum;
    const int axes[] = {ABS_MT_POSITION_X, ABS_MT_POSITION_Y, ABS_MT_TRACKING_ID};
    for (size_t j = 0; j < COUNT(axes); j++) {
        int32_t values[1 + COUNT(d->slotdata)] = {axes[j]};
        if (ioctl(d->fd, EVIOCGMTSLOTS(sizeof values), values) < 0)
            continue;
        for (int i = 0; i <= slot.maximum - slot.minimum && i < (int)COUNT(d->slotdata); i++) {
            int v = values[i + 1];
            if (axes[j] == ABS_MT_POSITION_X)
                d->slotdata[i].x = v;
            if (axes[j] == ABS_MT_POSITION_Y)
                d->slotdata[i].y = v;
            if (axes[j] == ABS_MT_TRACKING_ID && v >= 0) {
                d->slotdata[i].active = true;
                s->mode = BLOCK;
                s->fingers++;
            }
        }
    }
}
static void report(Device *d, Pad *s, double now) {
    Frame f = {.click = d->click};
    for (int i = 0; i < 32; i++) {
        if (!d->slotdata[i].active)
            continue;
        if (d->slotdata[i].palm || f.n >= 3) {
            f.n = 4;
            break;
        }
        f.p[f.n++] =
            (Point){(d->slotdata[i].x - d->x.minimum) * 149. / (d->x.maximum - d->x.minimum),
                    (d->slotdata[i].y - d->y.minimum) * 68. / (d->y.maximum - d->y.minimum)};
    }
    s->scrollMode = scroll_mode();
    if (f.n == 3 && s->fingers != 3)
        s->no_drag = !prefs.drag;
    frame(s, f, now);
}
static bool process(Device *d, Pad *s, struct input_event e) {
    if (e.type == EV_SYN && e.code == SYN_DROPPED)
        return false;
    if (e.type == EV_SYN && e.code == SYN_REPORT)
        report(d, s, d->monotonic ? e.time.tv_sec * 1000. + e.time.tv_usec / 1000. : millis());
    if (e.type == EV_KEY && e.code == BTN_LEFT)
        d->click = e.value;
    if (e.type != EV_ABS)
        return true;
    if (e.code == ABS_MT_SLOT)
        d->slot = e.value - d->base;
    int i = d->slot;
    if (i < 0 || i >= 32)
        return false;
    switch (e.code) {
    case ABS_MT_TRACKING_ID:
        d->slotdata[i].active = e.value >= 0;
        if (e.value < 0)
            d->slotdata[i].palm = false;
        break;
    case ABS_MT_POSITION_X:
        d->slotdata[i].x = e.value;
        break;
    case ABS_MT_POSITION_Y:
        d->slotdata[i].y = e.value;
        break;
    case ABS_MT_TOOL_TYPE:
        d->slotdata[i].palm = e.value == MT_TOOL_PALM;
        break;
    }
    return true;
}
static bool typed(struct input_event e) {
    if (e.type != EV_KEY || !e.value || e.code >= BTN_MISC)
        return false;
    return !is_modifier(e.code);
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
static void run(Device *d, int kb) {
    Pad s = {0};
    failed = false;
    pinching = false;
    mouse = create_device(false);
    touch = create_device(true);
    if (mouse < 0 || touch < 0) {
        puts("HB:input-error");
        perror("create uinput");
        goto done;
    }
    start_router(kb);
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
    fprintf(stderr, "HB416 active\n");
    struct pollfd p[] = {{kb, POLLIN, 0}, {d->fd, POLLIN, 0}, {channel, POLLIN, 0}, {0, POLLIN, 0}};
    char line[sizeof foreground + 16];
    size_t used = 0;
    while (!stop && !failed) {
        int ready = poll(p, 4, norm(s.speed) && s.mode == IDLE ? 12 : 1000);
        if (ready < 0 && errno != EINTR)
            break;
        if (ready <= 0) {
            coast(&s, millis());
            continue;
        }
        if (p[3].revents) {
            if (!control())
                break;
            s.speed = s.wheel = (Point){0};
            sync_mapping(kb);
            change_focus(kb, focus);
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
                        if (s.mode != IDLE)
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
            if (i == 0 && pending) {
                change_focus(kb, focus);
                continue;
            }
            for (size_t j = 0; j < (size_t)len / sizeof *events; j++) {
                if (i == 0) {
                    if (grabbed && events[j].type == EV_SYN && events[j].code == SYN_DROPPED)
                        goto done;
                    keyboard_event(events[j]);
                    if (typed(events[j]) && !command.extra)
                        typing(&s, millis());
                } else if (!process(d, &s, events[j]))
                    goto done;
            }
        }
    }
done:
    puts("HB:offline");
    stop_router(kb);
    end_motion(&s);
    close(d->fd);
    if (kb >= 0)
        close(kb);
    if (mouse >= 0)
        close(mouse);
    if (touch >= 0)
        close(touch);
}
int main(int argc, char **argv) {
    signal(SIGTERM, onexit);
    signal(SIGINT, onexit);
    if (argc == 2 && !strcmp(argv[1], "--check-output")) {
        int a = create_device(false), b = create_device(true);
        fprintf(stderr, "Mouse created=%d pinch created=%d (no events sent)\n", a >= 0, b >= 0);
        if (a >= 0)
            close(a);
        if (b >= 0)
            close(b);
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
            run(&d, kb);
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
        if (!stop && poll(p, 2, watch < 0 ? 5000 : 30000) > 0) {
            if (p[1].revents && !control())
                break;
            if (p[0].revents) {
                char buf[4096];
                while (read(watch, buf, sizeof buf) > 0) {
                }
                usleep(350000);
            }
        }
    }
    return 0;
}
