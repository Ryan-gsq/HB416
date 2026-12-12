// Exercise real evdev parsing and serialized Linux input records with pipes.
// Never open a physical input or uinput device in this test.
#define main bridge_entry
#include "bridge.c"
#undef main
#include <assert.h>
static Device dev = {.x = {.maximum = 4687}, .y = {.maximum = 2151}};
static Pad pad;
static void feed(int type, int code, int v) {
    assert(process(&dev, &pad, (struct input_event){.type = type, .code = code, .value = v}));
}
static void finger(int slot, int x) {
    feed(EV_ABS, ABS_MT_SLOT, slot);
    feed(EV_ABS, ABS_MT_TRACKING_ID, x < 0 ? -1 : slot + 1);
    if (x >= 0) {
        feed(EV_ABS, ABS_MT_POSITION_X, x);
        feed(EV_ABS, ABS_MT_POSITION_Y, 650);
    }
}
static void commit(void) { feed(EV_SYN, SYN_REPORT, 0); }
static int count_events(int fd, int type, int code) {
    struct input_event e;
    int count = 0;
    while (read(fd, &e, sizeof e) == sizeof e)
        if (e.type == type && e.code == code)
            count++;
    return count;
}
int main(void) {
    int m[2], t[2];
    assert(pipe(m) == 0 && pipe(t) == 0);
    mouse = m[1];
    touch = t[1];
    finger(0, 2077);
    commit();
    feed(EV_ABS, ABS_MT_POSITION_X, 2125);
    commit();
    finger(0, -1);
    commit();
    finger(0, 1200);
    finger(1, 1900);
    commit();
    finger(0, 1000);
    finger(1, 2100);
    commit();
    assert(pinching);
    finger(0, -1);
    finger(1, -1);
    commit();
    assert(!pinching);
    assert(!process(&dev, &pad, (struct input_event){.type = EV_SYN, .code = SYN_DROPPED}));
    assert(!failed);
    close(mouse);
    close(touch);
    assert(count_events(m[0], EV_REL, REL_X) == 1);
    assert(count_events(t[0], EV_ABS, ABS_MT_TRACKING_ID) == 4);
    int local[2], remote[2];
    assert(pipe(local) == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, remote) == 0);
    clonefd = local[1];
    channel = remote[1];
    for (int filtered = 0; filtered < 2; filtered++) {
        grabbed = filtered;
        focus = filtered;
        for (int value = 1; value >= 0; value--) {
            keyboard_event(
                (struct input_event){.type = EV_MSC, .code = MSC_SCAN, .value = 0x700b1});
            keyboard_event(
                (struct input_event){.type = EV_KEY, .code = KEY_UNKNOWN, .value = value});
        }
    }
    native_cmd = true;
    for (int filtered = 0; filtered < 2; filtered++) {
        grabbed = filtered;
        focus = filtered;
        for (int value = 1; value >= 0; value--) {
            keyboard_event(
                (struct input_event){.type = EV_MSC, .code = MSC_SCAN, .value = 0x700b1});
            keyboard_event(
                (struct input_event){.type = EV_KEY, .code = KEY_LEFTMETA, .value = value});
        }
    }
    close(clonefd);
    close(channel);
    assert(count_events(local[0], EV_KEY, KEY_LEFTMETA) == 2);
    unsigned char packet[6] = {0};
    assert(read(remote[0], packet, 6) == 6);
    assert(!memcmp(packet, (unsigned char[]){0, KEY_LEFTMETA, 1, 0, KEY_LEFTMETA, 0}, 6));
    assert(read(remote[0], packet, 6) == 6);
    assert(!memcmp(packet, (unsigned char[]){0, KEY_LEFTMETA, 1, 0, KEY_LEFTMETA, 0}, 6));
    puts("ARM64 protocol B and B1 to Command replay passed");
    return 0;
}
