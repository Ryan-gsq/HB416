#include "gesture.h"
#include <assert.h>
#include <stdio.h>
static int count[16], held;
static double dx, dy, zoom, peak;
enum { PINCH = 12, LIFT = 13 };
static Point center;
void pinch(double scale, Point offset) {
    count[scale ? PINCH : LIFT]++;
    zoom = scale;
    center = offset;
}
void emit(Action a, double x, double y) {
    count[a]++;
    if (a == LEFT) {
        assert(held != (int)x);
        held = x;
    }
    if (a == FINE_WHEEL) {
        peak = fmax(peak, fmax(fabs(x), fabs(y)));
        dx += x / SUBSTEPS;
        dy += y / SUBSTEPS;
    }
    if (a == WHEEL || a == MOVE) {
        dx += x;
        dy += y;
    }
}
static Pad s;
static void feed(int n, double x, double y, double span, int t) {
    Frame f = {.n = n, .p = {{x - span / 2, y}, {x + span / 2, y}, {x, y}}};
    frame(&s, f, t);
}
#define F(n, x, y, t) feed(n, x, y, 0, t)
#define UP(t) F(0, 0, 0, t)
static void reset(void) {
    assert(!held);
    s = (Pad){0};
    peak = dx = dy = zoom = 0;
    for (int i = 0; i < 16; i++)
        count[i] = 0;
}
static double local_scroll(int percent, int frames, int dt) {
    reset();
    opt = INITIAL_OPTIONS;
    opt.scroll = percent;
    s.scrollMode = LOCAL_SMOOTH;
    for (int i = 0; i <= frames; i++)
        feed(2, 50, 10 + 16. * i / frames, 22, 100 + i * dt);
    double heldDistance = dy;
    double now = 100 + (frames + 1) * dt;
    UP(now);
    for (int i = 1; i <= 100; i++)
        coast(&s, now + i * 12);
    assert(!count[WHEEL] && !count[LEFT] && !count[RIGHT]);
    assert(peak <= MAX_SUBSTEPS);
    if (frames == 50)
        assert(heldDistance == dy);
    return dy;
}
static void scroll_and_pan_test(void) {
    double slow = local_scroll(20, 50, 20), normal = local_scroll(100, 50, 20),
           fast = local_scroll(250, 50, 20);
    assert(slow > 0 && fabs(slow * 5 - normal) < .08 && fabs(fast - 2.5 * normal) < .06);
    assert(peak < 10 && count[FINE_WHEEL] > 35);
    assert(local_scroll(100, 6, 20) < 3.3);
    assert(local_scroll(100, 3, 5) <= 3. * MAX_SUBSTEPS / SUBSTEPS);
    reset();
    s.scrollMode = LOCAL_SMOOTH;
    feed(2, 30, 30, 20, 10);
    feed(2, 30, 34, 20, 30);
    double before = dy;
    feed(2, 30, 0, 20, 50);
    UP(60);
    coast(&s, 75);
    assert(dy == before);
    reset();
    s.scrollMode = LOCAL_SMOOTH;
    feed(2, 50, 30, 20, 10);
    feed(2, 50, 30, 30, 35);
    feed(2, 55, 27, 36, 55);
    assert(zoom == 1.8 && center.x == 5 && center.y == -3);
    feed(2, 45, 35, 36, 75);
    assert(zoom == 1.8 && center.x == -5 && center.y == 5);
    UP(90);
    assert(count[LIFT] == 1 && !count[WHEEL] && !count[FINE_WHEEL]);
    feed(2, 50, 30, 20, 140);
    feed(2, 50, 27, 20, 160);
    UP(170);
    assert(dy < 0 && count[FINE_WHEEL] && !count[RIGHT]);
    reset();
    s.scrollMode = LOCAL_WHEEL;
    for (int i = 0; i <= 15; i++)
        F(2, 0, i * 4, 100 + i * 10);
    UP(260);
    assert(dy > 0 && dy <= 2 && !norm(s.speed));
    reset();
    opt = INITIAL_OPTIONS;
}
static void interruptions(void) {
    reset();
    feed(2, 30, 20, 15, 10);
    F(1, 35, 20, 30);
    feed(2, 95, 20, 35, 50);
    UP(60);
    assert(!count[RIGHT] && !count[PINCH] && !count[WHEEL]);
    frame(&s, (Frame){.click = true}, 100);
    frame(&s, (Frame){.n = 1, .click = true}, 105);
    UP(120);
    assert(!held && count[LEFT] == 2);
    reset();
    F(1, 5, 10, 100);
    UP(150);
    end_motion(&s); // a window switch must disarm double-tap dragging
    F(1, 5, 10, 160);
    assert(!held);
    UP(170);
    reset();
    feed(2, 30, 20, 15, 200);
    feed(2, 30, 20, 25, 220);
    F(3, 30, 20, 230);
    UP(240);
    assert(count[LIFT] == 1 && !count[RIGHT] && !count[LEFT]);
    reset();
    F(1, 0, 0, 100);
    F(1, 10, 10, 80);
    UP(150);
    assert(!count[MOVE] && !count[LEFT]);
}
// Deterministic stress test, including palms, staggered fingers, stops and typing.
static void stress(void) {
    reset();
    unsigned seed = 416;
    for (int i = 1; i <= 100000; ++i) {
        seed = seed * 1664525u + 1013904223u;
        double t = i * 10.;
        if (!(seed & 63)) typing(&s, t);
        if (!(seed & 127)) end_motion(&s);
        feed(seed % 5, (seed >> 8) % 100, (seed >> 16) % 60, (seed >> 24) % 35, t);
        assert(held == s.down && isfinite(dx) && isfinite(dy));
        assert((s.mode == ZOOM) == (zoom > 0));
    }
    end_motion(&s);
    assert(!held && !zoom);
}
int main(void) {
    interruptions();
    stress();
    scroll_and_pan_test();
    reset();
    F(1, 0, 0, 10);
    UP(100);
    assert(count[LEFT] == 2);
    F(1, 0, 0, 150);
    UP(200);
    assert(count[LEFT] == 4);
    reset();
    F(1, 0, 0, 10);
    UP(100);
    F(1, 0, 0, 150);
    F(1, 20, 0, 180);
    assert(held && dx > 0);
    UP(200);
    reset();
    F(1, 0, 0, 10);
    F(1, 2, 0, 110);
    double slow = dx;
    F(1, 4, 0, 120);
    assert(dx > 2 * slow);
    UP(130);
    assert(!count[LEFT]);
    reset();
    F(1, 0, 0, 10);
    F(2, 0, 0, 30);
    F(1, 0, 0, 60);
    UP(70);
    assert(count[RIGHT] == 2 && !count[LEFT]);
    reset();
    feed(2, 50, 0, 20, 10);
    feed(2, 50, 0, 30, 35);
    assert(zoom == 1.5);
    feed(2, 50, 0, 10, 55);
    assert(zoom == .5);
    F(1, 0, 0, 60);
    UP(70);
    assert(count[LIFT] == 1 && !count[WHEEL] && !count[LEFT] && !count[RIGHT]);
    reset();
    F(2, 0, 0, 10);
    F(2, 0, 9, 30);
    UP(40);
    double initial = dy;
    coast(&s, 65);
    assert(dy > initial && initial > 0);
    F(1, 0, 0, 70);
    initial = dy;
    coast(&s, 90);
    assert(dy == initial);
    UP(330);
    reset();
    F(2, 0, 0, 10);
    F(2, 12, 0, 30);
    UP(300);
    initial = dx;
    coast(&s, 315);
    assert(dx == initial && dx < 0 && !dy);
    reset();
    F(3, 0, 0, 10);
    F(3, 0, -9, 60);
    F(3, 0, -30, 100);
    UP(150);
    assert(count[HOME] == 1);
    reset();
    F(3, 0, 0, 10);
    F(3, 0, 9, 60);
    UP(100);
    assert(count[RECENTS]);
    reset();
    F(3, 0, 0, 10);
    F(3, -10, 0, 60);
    UP(100);
    F(3, 0, 0, 150);
    F(3, 10, 0, 200);
    UP(240);
    assert(count[PREV] && count[NEXT]);
    reset();
    F(3, 0, 0, 10);
    F(3, 12, 0, 320);
    assert(held && dx > 0 && !count[NEXT]);
    end_motion(&s);
    assert(!held);
    reset();
    typing(&s, 10);
    F(1, 0, 0, 40);
    F(1, 15, 0, 350);
    UP(390);
    assert(!dx && !count[LEFT]);
    F(1, 0, 0, 500);
    UP(600);
    assert(count[LEFT] == 2);
    reset();
    frame(&s, (Frame){.click = true}, 10);
    assert(held);
    UP(50);
    assert(!held);
    reset();
    F(4, 0, 0, 10);
    F(1, 0, 0, 100);
    UP(150);
    assert(!count[LEFT]);
    reset();
    feed(2, 30, 20, 15, 10);
    feed(2, 30, 20, 28, 35);
    typing(&s, 40);
    assert(count[LIFT] == 1);
    reset();
    opt.tap = 0;
    F(1, 0, 0, 10);
    UP(40);
    assert(!count[LEFT]);
    opt = INITIAL_OPTIONS;
    opt.natural = 0;
    F(2, 0, 0, 100);
    F(2, 0, 12, 140);
    assert(dy < 0);
    UP(145);
    opt.inertia = 0;
    double oldY = dy;
    coast(&s, 155);
    assert(dy == oldY);
    reset();
    opt.reject = 0;
    typing(&s, 10);
    F(1, 0, 0, 30);
    UP(60);
    assert(count[LEFT] == 2);
    reset();
    opt.accel = 0;
    opt.speed = 200;
    F(1, 0, 0, 10);
    F(1, 5, 0, 20);
    assert(dx == 30);
    reset();
    opt.zoom = 200;
    feed(2, 30, 20, 20, 10);
    feed(2, 30, 20, 30, 50);
    assert(zoom == 2.25);
    puts("Gesture tests passed");
}
