#pragma once
#include "options.h"
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    double x, y;
} Point;
typedef struct {
    Point p[3];
    int n;
    bool click;
} Frame;
typedef enum { MOVE, LEFT, RIGHT, WHEEL, FINE_WHEEL, HOME, RECENTS, PREV, NEXT } Action;
void emit(Action, double, double);
void pinch(double scale, Point offset);
typedef enum { REMOTE_WHEEL, LOCAL_SMOOTH, LOCAL_WHEEL } ScrollMode;
enum { SUBSTEPS = 64, MAX_SUBSTEPS = 24 };
typedef enum { IDLE, POINT, PAIR, SCROLL, ZOOM, TRIPLE, DRAG, BLOCK } Mode;
typedef struct {
    Mode mode;
    ScrollMode scrollMode;
    int samples, fingers;
    double start, last, tap, muted, span, travel, wheelTime;
    Point origin, prev, residual, wheel, speed;
    bool down, physical, second, no_drag, lifting;
} Pad;
// Coordinates are bounded by the physical pad dimensions.
static double norm(Point a) { return sqrt(a.x * a.x + a.y * a.y); }
static Point diff(Point a, Point b) { return (Point){a.x - b.x, a.y - b.y}; }
static void left(Pad *s, bool down) {
    if (s->down != down)
        emit(LEFT, down, 0);
    s->down = down;
}
static void end_motion(Pad *s) {
    if (s->mode == ZOOM)
        pinch(0, (Point){0});
    left(s, false);
    s->mode = s->fingers || s->physical ? BLOCK : IDLE;
    s->second = s->lifting = false;
    s->tap = 0;
    s->speed = (Point){0};
}
static void typing(Pad *s, double now) {
    if (!opt.reject)
        return;
    s->muted = now + opt.delay;
    end_motion(s);
}
static void integral(Point *r, Action a, double x, double y) {
    r->x += x;
    r->y += y;
    int dx = trunc(r->x), dy = trunc(r->y);
    if (dx || dy)
        emit(a, dx, dy);
    r->x -= dx;
    r->y -= dy;
}
// Integrate distances, not event counts. The Android adapter supports 1/64 of a
// wheel step. Remote clients that normalize each event to one line keep whole ticks.
static void scroll_by(Pad *s, Point delta, double now) {
    bool remote = s->scrollMode == REMOTE_WHEEL;
    double scale = (opt.natural ? 1 : -1) * opt.scroll / (remote ? 320. : 800.);
    double x = -delta.x * scale, y = delta.y * scale;

    if (remote) {
        integral(&s->wheel, WHEEL, x, y);
        return;
    }
    if (s->scrollMode == LOCAL_SMOOTH) {
        // Saturate a single sample without queuing a tail after the fingers stop.
        integral(&s->wheel, FINE_WHEEL, fmax(-MAX_SUBSTEPS, fmin(MAX_SUBSTEPS, x * SUBSTEPS)),
                 fmax(-MAX_SUBSTEPS, fmin(MAX_SUBSTEPS, y * SUBSTEPS)));
        return;
    }
    // A coarse fallback is needed on ROMs without fractional pointer events.
    s->wheel.x = fmax(-1, fmin(1, s->wheel.x + x));
    s->wheel.y = fmax(-1, fmin(1, s->wheel.y + y));
    if (now - s->wheelTime >= 100 && (fabs(s->wheel.x) >= 1 || fabs(s->wheel.y) >= 1)) {
        integral(&s->wheel, WHEEL, 0, 0);
        s->wheelTime = now;
    }
}
static void coast(Pad *s, double now) {
    if (s->mode != IDLE || (!s->speed.x && !s->speed.y))
        return;
    double dt = now - s->last;
    if (dt <= 0)
        return;
    if (!opt.inertia || dt >= 100) {
        s->speed = (Point){0};
        return;
    }
    double tau = (s->scrollMode == REMOTE_WHEEL ? 1.55 : .60) * opt.inertia;
    double decay = exp(-dt / tau), t = tau * (1 - decay);
    scroll_by(s, (Point){s->speed.x * t, s->speed.y * t}, now);
    s->speed.x *= decay;
    s->speed.y *= decay;
    if (norm(s->speed) < (s->scrollMode == REMOTE_WHEEL ? .64 / opt.scroll : .006))
        s->speed = (Point){0};
    s->last = now;
}
static void finish_scroll(Pad *s, double now) {
    double speed = norm(s->speed);
    bool remote = s->scrollMode == REMOTE_WHEEL;
    bool fling = remote ? speed * opt.scroll / 320. >= .009
                        : (s->scrollMode == LOCAL_SMOOTH && s->samples >= 3 &&
                           now - s->start >= 45 && speed >= .115);
    if (!fling || !opt.inertia || now - s->last > (remote ? 65 : 42)) {
        s->speed = (Point){0};
        return;
    }
    // Limit local coasting distance even when data was batched by Bluetooth.
    if (!remote && speed > .16) {
        s->speed.x *= .16 / speed;
        s->speed.y *= .16 / speed;
    }
}
static void frame(Pad *s, Frame f, double now) {
    int n = f.n;
    bool pressed = f.click && !s->physical;
    s->physical = f.click;
    if (n > 3 || now < s->muted || (s->fingers && now < s->last)) {
        s->fingers = n;
        end_motion(s);
        return;
    }
    if (!n) {
        if (s->mode == IDLE) {
            left(s, f.click);
            if (f.click) {
                s->speed = (Point){0};
                s->tap = 0;
            }
            return;
        }
        if (s->mode == ZOOM)
            pinch(0, (Point){0});
        if (s->mode == SCROLL)
            finish_scroll(s, now);
        if (opt.tap && s->mode == POINT && !s->down && now - s->start < 210 && s->travel < 1.6) {
            left(s, true);
            s->tap = now;
        } else
            s->tap = 0;
        if (opt.tap && s->mode == PAIR && now - s->start < 245 && s->travel < 2 &&
            (!s->lifting || now - s->last <= 80)) {
            emit(RIGHT, 1, 0);
            emit(RIGHT, 0, 0);
        }
        left(s, f.click && s->mode != BLOCK);
        s->mode = IDLE;
        s->lifting = false;
        s->fingers = 0;
        s->last = now;
        return;
    }
    if (s->mode == BLOCK && s->fingers)
        return;
    // A staggered lift may finish a tap or fling, but must never become a new
    // zoom/scroll using a replacement finger and the previous pair's origin.
    if (n < s->fingers || s->lifting || (s->mode == ZOOM && n != 2)) {
        if (n == 1 && (s->mode == PAIR || s->mode == SCROLL) && now - s->last <= 80)
            s->lifting = true;
        else
            end_motion(s);
        return;
    }
    Point c = {0};
    for (int i = 0; i < n; i++) {
        c.x += f.p[i].x / n;
        c.y += f.p[i].y / n;
    }
    double span = n == 2 && s->mode != SCROLL ? norm(diff(f.p[0], f.p[1])) : 0;
    if (n > s->fingers) {
        s->second = opt.doubleDrag && n == 1 && s->tap > 0 && now - s->tap < 275;
        left(s, n == 1 && (s->second || f.click));
        s->tap = 0;
        s->speed = s->wheel = s->residual = (Point){0};
        s->start = s->last = now;
        s->fingers = n;
        s->origin = s->prev = c;
        s->travel = 0;
        s->samples = 0;
        s->span = span;
        s->mode = n == 1 ? POINT : n == 2 ? PAIR : TRIPLE;
    }
    Point d = diff(c, s->prev), total = diff(c, s->origin);
    double dt = fmax(5, now - s->last);
    s->travel = fmax(s->travel, norm(total));
    if (n == 1 && f.click)
        left(s, true);
    if (n == 1 && !f.click && s->down && !s->second) {
        end_motion(s);
        return;
    }
    if (n == 2 && pressed) {
        emit(RIGHT, 1, 0);
        emit(RIGHT, 0, 0);
        end_motion(s);
        return;
    }
    if (s->mode == TRIPLE) {
        if (!s->no_drag && now - s->start >= 270 && norm(diff(s->prev, s->origin)) < 4) {
            s->mode = DRAG;
            left(s, true);
        } else if (s->travel >= 8) {
            emit(fabs(total.x) > fabs(total.y) ? (total.x > 0 ? NEXT : PREV)
                                               : (total.y > 0 ? RECENTS : HOME),
                 0, 0);
            end_motion(s);
            return;
        }
    }
    if ((s->mode == POINT || s->mode == DRAG) && (s->travel > .45 || s->down)) {
        double v = norm(d) / dt, gain = opt.speed * .01 * (3 + .09 * opt.accel * v / (v + .30));
        integral(&s->residual, MOVE, d.x * gain, d.y * gain);
    }
    if (s->mode == PAIR) {
        double stretch = fabs(span - s->span);
        if (stretch > 2 && stretch > 1.3 * s->travel && s->span > 1) {
            s->mode = ZOOM;
            pinch(1, (Point){0});
        } else if (s->travel >= 1.7 && s->travel >= stretch * .65) {
            s->mode = SCROLL;
            if (s->scrollMode == REMOTE_WHEEL)
                d = total;
        }
    }
    if (s->mode == ZOOM) {
        double ratio = span / s->span;
        pinch(fmax(.12, fmin(2.8, opt.zoom == 100 ? ratio : pow(ratio, opt.zoom * .01))), total);
    }
    if (s->mode == SCROLL) {
        // Slot replacement or a dropped contact can teleport the centroid.
        if (s->scrollMode != REMOTE_WHEEL && norm(d) > 12) {
            s->speed = s->wheel = (Point){0};
            s->samples = 0;
        } else {
            if (fabs(d.x) < fabs(d.y) * .32)
                d.x = 0;
            if (fabs(d.y) < fabs(d.x) * .32)
                d.y = 0;
            scroll_by(s, d, now);
            if (s->scrollMode != REMOTE_WHEEL && dt > 65) {
                s->speed = (Point){0};
                s->samples = 0;
            } else {
                ++s->samples;
                s->speed.x = .55 * s->speed.x + .45 * d.x / dt;
                s->speed.y = .55 * s->speed.y + .45 * d.y / dt;
            }
        }
    }
    s->prev = c;
    s->last = now;
}
