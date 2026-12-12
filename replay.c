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
static void expect_packet(int fd, int code, int value) {
    unsigned char packet[4];
    assert(recv(fd, packet, sizeof packet, MSG_DONTWAIT) == sizeof packet);
    assert(packet[0] == window_id && packet[1] == (code >> 8) && packet[2] == (code & 255) &&
           packet[3] == value);
}
static void motion_test(void) {
    int remote[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, remote) == 0);
    channel = remote[1];
    window_id = 32;
    prefs = load_settings();
    emit(HOME, 0, 0);
    assert(!strcmp(actions[prefs.swipe[0]], "home"));
    expect_packet(remote[0], 0xfe00 | prefs.swipe[0], 0);
    window_changed(-1, "999 2:bad");
    assert(window_id == 32);
    focus = 2;
    window_changed(-1, "S 1");
    assert(scroll_mode() == LOCAL_SMOOTH);
    emit(FINE_WHEEL, -3, 4);
    expect_packet(remote[0], 0xfffd, 4);
    focus = 1;
    assert(scroll_mode() == REMOTE_WHEEL);
    window_changed(-1, "K 0");
    prefs.selected = prefs.enabled = true;
    assert(!filtering() && scroll_mode() == REMOTE_WHEEL);
    prefs.enabled = false;
    targeted = true;
    focus = 2;
    window_changed(-1, "S 0");
    assert(scroll_mode() == LOCAL_WHEEL);
    close(channel);
    close(remote[0]);
    channel = -1;
}
int main(void) {
    motion_test();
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
    finger(0, 1500);
    commit();
    feed(EV_ABS, ABS_MT_TRACKING_ID, 9);
    feed(EV_ABS, ABS_MT_POSITION_X, 4000);
    commit();
    assert(pad.mode == BLOCK);
    finger(0, -1);
    commit();
    finger(0, 1300);
    commit();
    feed(EV_ABS, ABS_MT_POSITION_X, -1);
    commit();
    assert(pad.mode == BLOCK);
    finger(0, -1);
    commit();
    assert(pad.mode == IDLE && !failed);
    assert(!process(&dev, &pad, (struct input_event){.type = EV_ABS, .code = ABS_MT_SLOT, .value = 32}));
    assert(!failed);
    close(mouse);
    close(touch);
    assert(count_events(m[0], EV_REL, REL_X) == 1);
    assert(count_events(t[0], EV_ABS, ABS_MT_TRACKING_ID) == 4);
    int local[2], remote[2];
    assert(pipe(local) == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, remote) == 0);
    clonefd = local[1];
    channel = remote[1];
    window_id = 121;
    for (int native = 0; native <= 1; native++) {
        native_cmd = native;
        for (int filtered = 0; filtered <= 1; filtered++) {
            grabbed = filtered;
            focus = filtered;
            for (int value = 1; value >= 0; value--) {
                keyboard_event(
                    (struct input_event){.type = EV_MSC, .code = MSC_SCAN, .value = 0x700b1});
                keyboard_event((struct input_event){
                    .type = EV_KEY, .code = native ? KEY_LEFTMETA : KEY_UNKNOWN, .value = value});
                if (filtered)
                    expect_packet(remote[0], KEY_LEFTMETA, value);
            }
        }
    }
    // An unrelated settings refresh must not pop a held local B1.
    grabbed = false;
    native_cmd = false;
    keyboard_event((struct input_event){.type = EV_MSC, .code = MSC_SCAN, .value = 0x700b1});
    keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_UNKNOWN, .value = 1});
    sync_keyboard(-1);
    assert(command.extra);
    keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_UNKNOWN, .value = 0});
    assert(!command.extra);
    grabbed = true;
    // One continuous Ctrl hold spans two chords and a focus change.
    keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_LEFTCTRL, .value = 1});
    expect_packet(remote[0], KEY_LEFTCTRL, 1);
    for (int value = 1; value >= 0; value--) {
        keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_C, .value = value});
        expect_packet(remote[0], KEY_C, value);
    }
    keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_SPACE, .value = 1});
    expect_packet(remote[0], KEY_SPACE, 1);
    release_keyboard(-1);
    expect_packet(remote[0], 0, 0);
    assert(!grabbed);
    grabbed = true;
    for (int kind = 1; kind <= 2; kind++) {
        focus = kind;
        prefs.selected = prefs.enabled = true;
        assert(filtering());
        for (int value = 1; value >= 0; value--) {
            keyboard_event((struct input_event){.type = EV_KEY, .code = KEY_Z, .value = value});
            expect_packet(remote[0], KEY_Z, value);
        }
        prefs.selected = false;
        assert(!filtering());
        prefs.enabled = false;
        prefs.selected = true;
        assert(!filtering());
    }
    focus = 0;
    prefs.enabled = true;
    assert(!filtering());
    close(clonefd);
    close(channel);
    assert(count_events(local[0], EV_KEY, KEY_LEFTMETA) == 4);
    unsigned char unexpected;
    assert(read(remote[0], &unexpected, 1) == 0);
    puts("ARM64 protocol B and B1 to Command replay passed");
    return 0;
}
