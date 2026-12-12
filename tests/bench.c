// ARM64 microbenchmarks, deterministic synthetic input. No physical or virtual HID devices.
#define main bridge_entry
#include "bridge.c"
#undef main
#include <assert.h>

static void focus_work(int n) {
    const char *lines[] = {"1 2:com.example.reader", "2 0:", "3 1:com.carriez.flutter_hbb", "4 0:"};
    for (int i = 0; i < n; i++) {
        window_changed(-1, lines[i % 4]);
        assert(filtering() == (i % 4 == 2));
    }
}

static void motion(int n, int fingers) {
    Pad pad = {0};
    Device dev = {.x = {.maximum = 4687}, .y = {.maximum = 2151}};
    for (int j = 0; j < fingers; j++) {
        assert(process(&dev, &pad, (struct input_event){.type=EV_ABS,.code=ABS_MT_SLOT,.value=j}));
        assert(process(&dev, &pad, (struct input_event){.type=EV_ABS,.code=ABS_MT_TRACKING_ID,.value=j+1}));
        dev.slotdata[j].x = 1200 + 800 * j;
        dev.slotdata[j].y = 800;
    }
    for (int i = 0; i < n; i++) {
        dev.slotdata[fingers - 1].x = (fingers == 2 ? 2000 : 1200) + (i % 16) * 80;
        dev.slotdata[0].y = 800 + (i % 16) * 32;
        report(&dev, &pad, i * 20.);
    }
    assert(pad.mode == (fingers == 2 ? ZOOM : POINT) && !failed);
    end_motion(&pad);
}

int main(int argc, char **argv) {
    assert(argc == 2);
    config_path = argv[1];
    prefs = load_settings();
    assert(freopen("/dev/null", "w", stdout));
    setvbuf(stdout, NULL, _IOLBF, 0);
    mouse = touch = open("/dev/null", O_WRONLY);
    assert(mouse >= 0);
    for (int round = 0; round < 8; round++) {
        int nf = 4000, nm = 12000;
        double a = millis();
        focus_work(nf);
        double b = millis();
        motion(nm, 1);
        double c = millis();
        motion(nm, 2);
        double d = millis();
        if (round)
            fprintf(stderr, "%.1f %.1f %.1f\n", (b-a)*1e6/nf, (c-b)*1e6/nm, (d-c)*1e6/nm);
    }
    return 0;
}
