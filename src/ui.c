#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "ui.h"

#define BLUE   0x088ce0
#define DIM    0x4a5866
#define TEXT   0xc8d4de
#define GREEN  0x4cc38a
#define AMBER  0xe5a53a
#define RED    0xe5534b
#define WHITE  0xffffff

#define MAX_COLS 400
#define MAX_ROWS 150

typedef struct { unsigned ch; unsigned fg; unsigned char dots; } Cell;

static Cell screen[MAX_ROWS][MAX_COLS];
static int W, H;

typedef struct { int x, y, w, h; } Rect;

static void put(int x, int y, unsigned ch, unsigned fg)
{
    if (x >= 0 && y >= 0 && x < W && y < H)
        screen[y][x] = (Cell){ ch, fg, 0 };
}

static void text(int x, int y, unsigned fg, int max, const char *fmt, ...)
{
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    for (int i = 0; buf[i] && i < max; i++)
        put(x + i, y, (unsigned char)buf[i], fg);
}

static Rect spotlight;          /* the panel the tutorial is pointing at */

static void panel(Rect r, const char *title)
{
    unsigned edge = r.x == spotlight.x && r.y == spotlight.y && r.w == spotlight.w
                  ? AMBER : DIM;
    for (int i = 1; i < r.w - 1; i++) {
        put(r.x + i, r.y, 0x2500, edge);
        put(r.x + i, r.y + r.h - 1, 0x2500, edge);
    }
    for (int j = 1; j < r.h - 1; j++) {
        put(r.x, r.y + j, 0x2502, edge);
        put(r.x + r.w - 1, r.y + j, 0x2502, edge);
    }
    put(r.x, r.y, 0x250c, edge);
    put(r.x + r.w - 1, r.y, 0x2510, edge);
    put(r.x, r.y + r.h - 1, 0x2514, edge);
    put(r.x + r.w - 1, r.y + r.h - 1, 0x2518, edge);
    text(r.x + 2, r.y, edge == AMBER ? AMBER : BLUE, r.w - 4, edge == AMBER ? " >> %s << " : " %s ", title);
}

/* A braille dot; (px, py) count dots from the rect's inner top left. */
static void dot(Rect r, int px, int py, unsigned fg)
{
    static const int bit[4][2] = { {0x01, 0x08}, {0x02, 0x10}, {0x04, 0x20}, {0x40, 0x80} };
    if (px < 0 || py < 0 || px >= (r.w - 2) * 2 || py >= (r.h - 2) * 4)
        return;
    Cell *c = &screen[r.y + 1 + py / 4][r.x + 1 + px / 2];
    if (!c->dots)
        c->ch = 0x2800;
    c->dots |= bit[py % 4][px % 2];
    c->ch = 0x2800 + c->dots;
    c->fg = fg;
}

static void line(Rect r, double x0, double y0, double x1, double y1, unsigned fg, int dash)
{
    double len = fmax(fabs(x1 - x0), fabs(y1 - y0));
    if (!(len < 4000))
        return;
    int n = (int)len + 1;
    for (int i = 0; i <= n; i++)
        if (!dash || (i / dash) % 2 == 0)
            dot(r, (int)lround(x0 + (x1 - x0) * i / n), (int)lround(y0 + (y1 - y0) * i / n), fg);
}

static void circle(Rect r, double cx, double cy, double rad, unsigned fg, int dash)
{
    int n = (int)fmin(2000, rad * 6.3) + 8;
    for (int i = 0; i < n; i++)
        if (!dash || (i / dash) % 2 == 0)
            dot(r, (int)lround(cx + rad * cos(i * 6.283185 / n)),
                (int)lround(cy + rad * sin(i * 6.283185 / n)), fg);
}

void format_met(char *out, int size, double t)
{
    long s = (long)t;
    snprintf(out, size, "T+%ld:%02ld:%02ld:%02ld", s / 86400, s / 3600 % 24, s / 60 % 60, s % 60);
}

static int blacked_out(const App *a)
{
    return a->setup.on[OPT_BLACKOUT] && occulted(&a->f);
}

static void draw_plot(const App *a, Rect r)
{
    static const char *names[VIEWS] = { "EARTH", "CISLUNAR", "MOON" };
    char title[64];
    snprintf(title, sizeof title, "PLOT BOARD / %s", names[a->view]);
    panel(r, title);

    const Flight *f = &a->f;
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    double cx = 0, cy = 0, span = a->view == VIEW_EARTH ? 14000 : MOON_D * 1.1;
    if (a->view == VIEW_MOON)
        cx = mx, cy = my, span = 16000;
    span /= a->zoom;
    int pw = (r.w - 2) * 2, ph = (r.h - 2) * 4;
    double k = fmin(pw, ph) / 2.0 / span;
#define SX(x) (pw / 2.0 + ((x) - cx) * k)
#define SY(y) (ph / 2.0 - ((y) - cy) * k)

    if (a->view == VIEW_SYSTEM)
        circle(r, SX(0), SY(0), MOON_D * k, DIM, 3);
    if (a->view == VIEW_EARTH)
        circle(r, SX(0), SY(0), (EARTH_R + ATMOSPHERE) * k, DIM, 2);
    circle(r, SX(0), SY(0), fmax(EARTH_R * k, 2), 0x3fa7d6, 0);
    circle(r, SX(mx), SY(my), fmax(MOON_R * k, 1.5), TEXT, 0);
    if (a->view != VIEW_EARTH)
        circle(r, SX(mx), SY(my), MOON_SOI * k, DIM, 3);

    /* Predicted path. Near the Moon it is drawn relative to the Moon. */
    const Path *p = &a->path;
    double lx = 0, ly = 0;
    for (int i = 0; i < p->n; i++) {
        double x = p->x[i], y = p->y[i];
        if (a->view == VIEW_MOON) {
            double ax, ay;
            moon_pos(f, p->t[i], &ax, &ay);
            x += mx - ax;
            y += my - ay;
        }
        double sx = SX(x), sy = SY(y);
        if (i)
            line(r, lx, ly, sx, sy, a->plan == PLAN_IDLE ? BLUE : AMBER, 0);
        lx = sx, ly = sy;
    }

    /* Where the Moon will be at closest approach. */
    if (a->view == VIEW_SYSTEM && p->moon_alt < MOON_SOI) {
        double ax, ay;
        moon_pos(f, p->moon_t, &ax, &ay);
        circle(r, SX(ax), SY(ay), fmax(MOON_R * k, 4), GREEN, 0);
        int gx = (int)lround(SX(ax)), gy = (int)lround(SY(ay));
        if (gx >= 0 && gy >= 0 && gx < pw && gy < ph)
            put(r.x + 1 + gx / 2, r.y + 1 + gy / 4, '+', GREEN);
    }

    Flight e = ground_estimate(&a->setup, &a->g, f);
    for (int i = DEBRIS; i <= TANK; i++) {
        const Mark *m = &a->ev.m[i];
        if (m->state != MARK_LIVE || a->view == VIEW_MOON)
            continue;
        double rad = (i == DEBRIS ? DEBRIS_RADIUS : TANK_RADIUS) * k;
        circle(r, SX(m->x), SY(m->y), fmax(rad, 2.5), i == DEBRIS ? RED : AMBER, 0);
    }
    double px = SX(e.x), py = SY(e.y);
    int col = r.x + 1 + (int)lround(px) / 2, row = r.y + 1 + (int)lround(py) / 4;
    if (px >= 0 && py >= 0 && px < pw && py < ph)
        put(col, row, blacked_out(a) ? '?' : '@', WHITE);
    text(r.x + 2, r.y + r.h - 2, DIM, r.w - 4, "scale %.0f km", span);
#undef SX
#undef SY
}

static unsigned strain_colour(double s)
{
    return s < 0.55 ? GREEN : s < 0.95 ? AMBER : RED;
}

static void draw_vehicle(const App *a, Rect r)
{
    panel(r, "VEHICLE");
    if (blacked_out(a)) {
        text(r.x + 2, r.y + 1, AMBER, r.w - 4, "NO SIGNAL");
        return;
    }
    const Body *b = &a->body;
    int pw = (r.w - 2) * 2, ph = (r.h - 2) * 4;
    double k = fmin(pw / 21.0, ph / 12.0);
    /* Nose up, so the arrays spread across the panel and sag downwards. */
#define VX(n) (pw / 2.0 - (n).y * k)
#define VY(n) (ph / 2.0 - ((n).x - 0.8) * k)
    for (int i = 0; i < b->ns; i++) {
        const Spring *s = &b->s[i];
        if (s->broken)
            continue;
        Node pn = b->n[s->a], qn = b->n[s->b];
        const Node *p = &pn, *q = &qn;
        double load = fabs(hypot(q->x - p->x, q->y - p->y) / s->rest - 1) / s->limit;
        unsigned c = load < 0.3 ? (p->part == PANEL_L || p->part == PANEL_R ? BLUE : TEXT)
                                : strain_colour(load);
        /* Stowed arrays are drawn concertinaed against the bus. */
        if (b->folded && b->attached[s->a] && b->attached[s->b]) {
            for (int k2 = 0; k2 < 2; k2++) {
                Node *n = k2 ? &qn : &pn;
                if (n->part == PANEL_L || n->part == PANEL_R)
                    n->y = (n->y > 0 ? 1 : -1) * (1 + (fabs(n->y) - 1) * 0.12);
            }
            c = DIM;
            if (p->part != PANEL_L && p->part != PANEL_R && q->part != PANEL_L && q->part != PANEL_R)
                c = TEXT;
        }
        line(r, VX(*p), VY(*p), VX(*q), VY(*q), c, 0);
    }
    if (burning(&a->f)) {
        double len = 1 + 3 * a->f.burns[0].throttle + 0.4 * sin(a->f.t * 40);
        Node e = { .x = -1.6, .y = 0 }, tip = { .x = -1.6 - len, .y = 0 };
        line(r, VX(e), VY(e), VX(tip), VY(tip), AMBER, 1);
    }
#undef VX
#undef VY
}

static void draw_telemetry(const App *a, Rect r)
{
    panel(r, "TELEMETRY");
    const Flight *f = &a->f;
    int x = r.x + 2, y = r.y + 1, w = r.w - 4;
    Flight e = ground_estimate(&a->setup, &a->g, f);
    double mx, my;
    moon_pos(&e, e.t, &mx, &my);
    int near_moon = hypot(e.x - mx, e.y - my) < MOON_SOI;

    if (blacked_out(a)) {
        text(x, y++, AMBER, w, "LOSS OF SIGNAL");
        text(x, y++, DIM, w, "The Moon is in the way.");
        y += 3;
    } else {
        double g = (burning(f) ? fmin(f->burns[0].throttle, f->cap) * ACCEL_MAX : 0) + drag_accel(f);
        text(x, y++, TEXT, w, "ALT  %-9s %12.0f km", near_moon ? "(MOON)" : "(EARTH)",
             near_moon ? moon_alt(&e) : earth_alt(&e));
        text(x, y++, TEXT, w, "VEL            %12.3f km/s", hypot(e.vx, e.vy));
        text(x, y++, f->dv_left < 0.1 * f->budget ? AMBER : TEXT, w,
             "DV REMAINING   %12.0f m/s", f->dv_left);
        text(x, y++, TEXT, w, "LOAD           %12.1f m/s2", g);
        static const struct { const char *name; int part; } parts[] = {
            { "PORT", PANEL_L }, { "STBD", PANEL_R }, { "DISH", DISH },
        };
        int cx = x;
        for (int i = 0; i < 3; i++) {
            double s = body_strain(&a->body, parts[i].part);
            if (!body_has(&a->body, parts[i].part))
                text(cx, y, RED, 12, "%s LOST", parts[i].name);
            else if (i < 2 && f->folded)
                text(cx, y, DIM, 12, "%s STOWED", parts[i].name);
            else if (s >= 1)
                text(cx, y, AMBER, 12, "%s BENT", parts[i].name);
            else
                text(cx, y, strain_colour(s), 12, "%s %3.0f%%", parts[i].name, s * 100);
            cx += 12;
        }
        y++;
    }
    char extra[96] = "";
    int len = 0;
    if (a->setup.on[OPT_POWER])
        len += snprintf(extra + len, sizeof extra - len, "BATT %.0f%%  ", a->g.battery * 100);
    if (a->setup.on[OPT_TRACKING])
        len += snprintf(extra + len, sizeof extra - len, "TRK %.1fm/s  ",
                        tracking_sigma(&a->g, f->t));
    if (a->setup.on[OPT_DELAY])
        len += snprintf(extra + len, sizeof extra - len, "UPLINK %.0fs", uplink_delay(&a->setup, f));
    text(x, y++, a->setup.on[OPT_POWER] && a->g.battery < 0.3 ? RED : TEXT, w, "%s", extra);

    /* the most pressing item on the calendar */
    static const char *what[] = { "DEBRIS", "TANK", "STORM" };
    static const int order[] = { DEBRIS, STORM, TANK };
    for (int j = 0; j < 3; j++) {
        int i = order[j];
        const Mark *m = &a->ev.m[i];
        if (m->state != MARK_LIVE)
            continue;
        long s = (long)fmax(0, m->t - f->t);
        if (i == STORM) {
            text(x, y++, f->folded ? GREEN : RED, w, f->t < m->t ? "%s in %ld:%02ld  %s"
                 : "%s now  %ld:%02ld left  %s", what[i],
                 (f->t < m->t ? s : (long)(m->t + STORM_LENGTH - f->t)) / 3600,
                 (f->t < m->t ? s : (long)(m->t + STORM_LENGTH - f->t)) / 60 % 60,
                 f->folded ? "stowed" : "FOLD");
        } else {
            int good = i == DEBRIS ? a->miss[i] > DEBRIS_RADIUS
                                   : a->miss[i] >= 0 && a->miss[i] < TANK_RADIUS;
            text(x, y++, good ? GREEN : i == DEBRIS ? RED : AMBER, w,
                 "%s %ld:%02ld  pass %.0f km (%s %.0f)", what[i], s / 3600, s / 60 % 60,
                 a->miss[i], i == DEBRIS ? "need >" : "need <",
                 i == DEBRIS ? DEBRIS_RADIUS : TANK_RADIUS);
        }
        break;
    }

    const Path *p = &a->path;
    text(x, y++, DIM, w, a->plan == PLAN_IDLE ? "PREDICTED" : "PREDICTED WITH DRAFT");
    int good = f->mission == FLYBY ? p->moon_alt >= FLYBY_LOW && p->moon_alt <= FLYBY_HIGH
                                   : p->moon_alt < 15000 && p->status != HIT_MOON;
    char met[32];
    if (!p->n) {
        text(x, y++, DIM, w, "awaiting a launch");
        return;
    }
    if (f->mission != AEROBRAKE) {
        format_met(met, sizeof met, p->moon_t);
        text(x, y++, good ? GREEN : TEXT, w, "MOON CLOSEST   %12.0f km", p->moon_alt);
        text(x, y++, TEXT, w, "  AT           %15s", met);
    }
    if (p->status == HIT_EARTH && f->mission == AEROBRAKE && p->pass_apo >= 0)
        text(x, y++, AMBER, w, "DECAYS IN TIME: RAISE PERIGEE");
    else if (p->status == HIT_EARTH)
        text(x, y++, RED, w, "IMPACT / REENTRY: EARTH");
    else if (p->status == HIT_MOON)
        text(x, y++, RED, w, "IMPACT: MOON");

    switch (f->mission) {
    case FLYBY:
        if (p->status == FLYING)
            text(x, y++, p->perigee < ATMOSPHERE ? AMBER : TEXT, w,
                 "EARTH LOWEST   %12.0f km", p->perigee);
        break;
    case FREE_RETURN:
        if (p->entry_peri > -1e8)
            text(x, y++, p->entry_peri >= 0 && p->entry_peri <= 110 ? GREEN : RED, w,
                 "ENTRY PERIGEE  %12.0f km", p->entry_peri);
        else
            text(x, y++, DIM, w, "ENTRY PERIGEE     no return");
        text(x, y++, correction_dv(f, &a->g) > CORRECTION_LIMIT ? RED : TEXT, w,
             "CORRECTIONS    %7.0f /%3.0f m/s", correction_dv(f, &a->g), CORRECTION_LIMIT);
        break;
    case CAPTURE:
        if (p->lunar == 1) {
            text(x, y++, p->lunar_peri > 50 ? GREEN : RED, w,
                 "LUNAR PERI     %12.0f km", p->lunar_peri);
            text(x, y++, p->lunar_apo < 20000 ? GREEN : AMBER, w,
                 "LUNAR APO      %12.0f km", p->lunar_apo);
        } else {
            text(x, y++, DIM, w, "LUNAR ORBIT       not bound");
        }
        break;
    case SLINGSHOT:
        text(x, y++, p->c3 > 0 ? GREEN : TEXT, w, "ENERGY C3      %12.2f %s", p->c3,
             p->c3 > 0 ? "free" : "bound");
        break;
    case AEROBRAKE:
        if (p->pass_apo >= 0) {
            text(x, y++, p->pass_apo < 10000 ? GREEN : TEXT, w,
                 "APOGEE AFTER PASS %9.0f km", p->pass_apo);
            text(x, y++, TEXT, w, "PERIGEE AFTER     %9.0f km", p->pass_peri);
            text(x, y++, p->pass_load > 3 && !f->folded ? AMBER : TEXT, w,
                 "PEAK AIR LOAD     %9.1f m/s2", p->pass_load);
        } else {
            double peri, apo;
            orbit_shape(EARTH_MU, e.x, e.y, e.vx, e.vy, &peri, &apo);
            text(x, y++, TEXT, w, "APOGEE            %9.0f km", apo - EARTH_R);
            text(x, y++, TEXT, w, "PERIGEE           %9.0f km", peri - EARTH_R);
        }
        break;
    }
}

void ui_poll(const App *a, const char *go[3], char why[3][64])
{
    const Burn *d = &a->draft;
    double queued = 0;
    for (int i = 0; i < a->f.nburn; i++)
        if (a->f.burns[i].mode != LAUNCH)
            queued += a->f.burns[i].dv - a->f.burns[i].done;

    for (int i = 0; i < 3; i++)
        go[i] = "GO", why[i][0] = 0;
    int uses_air = a->f.mission == AEROBRAKE || a->f.mission == FREE_RETURN;
    int decays = a->f.mission == AEROBRAKE && a->path.pass_apo >= 0;
    if (a->path.status != FLYING && !decays) {
        go[0] = "NO-GO";
        snprintf(why[0], 64, "that trajectory ends in the ground");
    } else if (a->path.perigee < ATMOSPHERE && !uses_air) {
        go[0] = "NO-GO";
        snprintf(why[0], 64, "dips into the air at %.0f km", a->path.perigee);
    }
    if (d->mode == LAUNCH)
        return;     /* the booster's loads and fuel are its own */
    if (d->throttle > 0.9) {
        go[1] = "NO-GO";
        snprintf(why[1], 64, "arrays will not take that load");
    } else if (d->throttle > 0.6) {
        snprintf(why[1], 64, "arrays will run close to limits");
    }
    if (a->setup.on[OPT_DAMAGE] && a->f.mission == AEROBRAKE) {
        if (a->path.pass_load > 45) {
            go[1] = "NO-GO";
            snprintf(why[1], 64, "that pass burns us up");
        } else if (a->path.pass_load > 3 && !a->f.folded) {
            go[1] = "NO-GO";
            snprintf(why[1], 64, "fold the arrays for that pass");
        }
    }
    if (d->dv + queued > a->f.dv_left + 1e-6) {
        go[2] = "NO-GO";
        snprintf(why[2], 64, "only %.0f m/s unplanned", fmax(0, a->f.dv_left - queued));
    }
}

static void draw_plan(const App *a, Rect r)
{
    panel(r, "FLIGHT PLAN");
    int x = r.x + 2, y = r.y + 1, w = r.w - 4;
    char met[32];
    const Burn *d = &a->draft;
    if (a->over) {
        text(x, y, a->over > 0 ? GREEN : RED, w, a->over > 0 ? "MISSION SUCCESS" : "MISSION LOST");
        if (a->over > 0)
            text(x, y + 1, TEXT, w, "Score %d", a->score);
        text(x, y + 3, TEXT, w, !a->setup.campaign ? "r  fly it again   o  missions   q  quit"
             : a->over > 0 ? "r  next mission   o  shop and repairs   q  quit"
                           : "r  retry   o  shop and repairs   q  quit");
    } else if (a->plan == PLAN_DRAFT && d->mode == LAUNCH) {
        format_met(met, sizeof met, d->t);
        text(x, y++, AMBER, w, "LAUNCH     %s  (in %.0f s)", met, d->t - a->f.t);
        text(x, y++, TEXT, w, "heading %6.1f deg   speed %6.3f km/s",
             fmod(d->aim * 180 / 3.14159265358979 + 360, 360), d->dv / 1000);
        y++;
        text(x, y++, DIM, w, "left/right 0.1 deg  a/d 1  A/D 10");
        text(x, y++, DIM, w, "up/down 1 m/s  w/s 10");
        text(x, y++, DIM, w, "[ ] launch 10 min sooner / later");
        text(x, y++, DIM, w, "Enter poll the room  Esc scrub");
    } else if (a->plan == PLAN_DRAFT) {
        format_met(met, sizeof met, d->t);
        text(x, y++, AMBER, w, "NEW BURN   %s  (in %.0f s)", met, d->t - a->f.t);
        text(x, y++, TEXT, w, "%-10s %6.1f m/s  throttle %3.0f%%  %4.0f s",
             mode_names[d->mode], d->dv, fmin(d->throttle, a->f.cap) * 100,
             d->dv / (fmin(d->throttle, a->f.cap) * ACCEL_MAX));
        y++;
        text(x, y++, DIM, w, "left/right 10s  a/d 1min  A/D 10min");
        text(x, y++, DIM, w, "up/down 1  w/s 10  W/S 100  [ ] 0.1");
        text(x, y++, DIM, w, "m direction  t throttle");
        text(x, y++, DIM, w, "Enter poll the room  Esc scrub");
    } else if (a->plan == PLAN_POLL) {
        static const char *who[3] = { "FIDO ", "GUIDO", "EECOM" };
        const char *go[3];
        char why[3][64];
        ui_poll(a, go, why);
        int bad = 0;
        for (int i = 0; i < 3; i++) {
            int no = strcmp(go[i], "GO") != 0;
            bad |= no;
            text(x, y++, no ? RED : why[i][0] ? AMBER : GREEN, w, "%s  %-5s  %s", who[i], go[i], why[i]);
        }
        y++;
        text(x, y++, bad ? RED : GREEN, w, bad ? "Enter overrides and commits. Esc goes back."
                                                : "All stations go. Enter commits.");
    } else {
        if (!a->f.nburn)
            text(x, y++, DIM, w, "No burns queued. Press n.");
        for (int i = 0; i < a->f.nburn && y < r.y + r.h - 3; i++) {
            const Burn *b = &a->f.burns[i];
            format_met(met, sizeof met, b->t);
            if (b->mode == LAUNCH) {
                text(x, y++, TEXT, w, "%s LAUNCH %6.3f km/s %5.1f deg", met, b->dv / 1000,
                     fmod(b->aim * 180 / 3.14159265358979 + 360, 360));
                continue;
            }
            text(x, y++, i == 0 && burning(&a->f) ? AMBER : TEXT, w, "%s %-10s %5.0f m/s %3.0f%%",
                 met, mode_names[b->mode], b->dv - b->done, fmin(b->throttle, a->f.cap) * 100);
        }
        text(x, r.y + r.h - 3, DIM, w, "n burn x scrub f fold j skip o menu Tab");
        text(x, r.y + r.h - 2, DIM, w, "space hold  ,/. warp  +/- zoom  r  q");
    }
}

static void draw_log(const App *a, Rect r)
{
    panel(r, "FLIGHT DIRECTOR'S LOG");
    int n = r.h - 2, first = a->nlog > n ? a->nlog - n : 0;
    for (int i = first; i < a->nlog; i++)
        text(r.x + 2, r.y + 1 + i - first, i == a->nlog - 1 ? WHITE : TEXT, r.w - 4,
             "%s", a->log[i % LOG_LINES]);
}

/* to256 returns the nearest xterm 256-colour index to an 0xRRGGBB colour,
 * choosing between the 6x6x6 colour cube and the grey ramp.
 */
static int to256(unsigned c)
{
    int r = c >> 16 & 255, g = c >> 8 & 255, b = c & 255;
    int q[3] = {r, g, b}, v[3], idx = 16, cube = 0, grey = 0;
    for (int i = 0; i < 3; i++) {
        int k = q[i] < 48 ? 0 : q[i] < 115 ? 1 : (q[i] - 35) / 40;
        v[i] = k ? 55 + 40 * k : 0;
        idx += k * (i == 0 ? 36 : i == 1 ? 6 : 1);
        cube += (q[i] - v[i]) * (q[i] - v[i]);
    }
    int m = (r + g + b) / 3;
    int gi = m < 8 ? 0 : m > 238 ? 23 : (m - 3) / 10;
    int gv = 8 + 10 * gi;
    for (int i = 0; i < 3; i++)
        grey += (q[i] - gv) * (q[i] - gv);
    return grey < cube ? 232 + gi : idx;
}

/* 24-bit only where the terminal says it can: elsewhere the numbers in the
 * code get read one by one, and a stray 102 paints the screen lime green. */
static int truecolor(void)
{
    const char *c = getenv("COLORTERM");
    if (getenv("STY"))          /* GNU screen */
        return 0;
    return (c && (!strcmp(c, "truecolor") || !strcmp(c, "24bit"))) ||
           getenv("WT_SESSION");
}

static char *colour(char *p, int layer, unsigned c, int full)
{
    if (full)
        return p + sprintf(p, "\033[%d;2;%u;%u;%um", layer, c >> 16, c >> 8 & 255, c & 255);
    return p + sprintf(p, "\033[%d;5;%dm", layer, to256(c));
}

static void draw_lesson(const App *a, Rect r)
{
    const Lesson *l = &lessons[a->lesson - 1];
    char title[48];
    snprintf(title, sizeof title, "INSTRUCTOR %d/%d", a->lesson, lesson_count);
    panel(r, title);
    int x = r.x + 2, y = r.y + 1, w = r.w - 4;
    for (const char *t = l->text; *t;) {
        int n = (int)strcspn(t, "\n");
        text(x, y++, WHITE, w, "%.*s", n, t);
        t += n + (t[n] == '\n');
    }
    if (*l->label)
        text(x, r.y + r.h - 3, AMBER, w, "%s %s", a->typed < (int)strlen(l->keys)
             ? "PRESSING:" : "YOU'D PRESS:", l->label);
    text(x, r.y + r.h - 2, a->ready ? GREEN : DIM, w, "%s",
         !a->ready ? "watch...            Esc leaves"
         : a->lesson == lesson_count ? "Enter: take the controls"
                                     : "Enter: next step    Esc leaves");
}

static void flush_screen(void)
{
    static char out[MAX_ROWS * MAX_COLS * 24];
    char *p = out;
    unsigned last = ~0u;
    int full = truecolor();
    p += sprintf(p, "\033[?2026h\033[H");
    p = colour(p, 48, 0x000000, full);                  /* black sky */
    for (int y = 0; y < H; y++) {
        if (y)
            p += sprintf(p, "\r\n");
        for (int x = 0; x < W; x++) {
            Cell c = screen[y][x];
            if (c.fg != last && c.ch != ' ') {
                p = colour(p, 38, c.fg, full);
                last = c.fg;
            }
            if (c.ch < 0x80) {
                *p++ = (char)c.ch;
            } else {
                *p++ = (char)(0xe0 | c.ch >> 12);
                *p++ = (char)(0x80 | (c.ch >> 6 & 63));
                *p++ = (char)(0x80 | (c.ch & 63));
            }
        }
    }
    p += sprintf(p, "\033[0m\033[?2026l");
    for (char *q = out; q < p;) {
        ssize_t n = write(STDOUT_FILENO, q, p - q);
        if (n <= 0)
            break;
        q += n;
    }
}

static void draw_modal(const App *a)
{
    const Setup *m = &a->menu;
    const Campaign *c = &a->camp;
    int tall = 20 + OPTIONS - 7 + (m->campaign ? SHOP_ROWS : 0);
    Rect r = { (W - 88) / 2, (H - tall) / 2, 88, tall };
    for (int j = 0; j < r.h; j++)
        for (int i = 0; i < r.w; i++)
            put(r.x + i, r.y + j, ' ', TEXT);
    panel(r, "MISSION BRIEFING");
    int x = r.x + 3, y = r.y + 1, w = r.w - 6;
#define ROW(n) (a->cursor == (n) ? BLUE : TEXT), w
#define MARK(n) (a->cursor == (n) ? '>' : ' ')

    if (m->campaign)
        text(x, y++, ROW(ROW_CAMPAIGN), "%c CAMPAIGN  < ON >   flight %d   credits %d   damage %d",
             MARK(ROW_CAMPAIGN), c->stage + 1, c->credits, campaign_damage(c));
    else
        text(x, y++, ROW(ROW_CAMPAIGN), "%c CAMPAIGN  < OFF >", MARK(ROW_CAMPAIGN));
    text(x, y++, ROW(ROW_MISSION), m->campaign ? "%c MISSION     %s" : "%c MISSION   < %s >",
         MARK(ROW_MISSION), mission_labels[m->mission].name);
    text(x + 4, y++, GREEN, w - 4, "%s", mission_goal[m->mission]);
    text(x, y++, ROW(ROW_LAUNCH), "%c LAUNCH    < %s >", MARK(ROW_LAUNCH),
         m->mission == AEROBRAKE ? "already in high orbit"
         : m->direct ? "STRAIGHT UP" : "PARKING ORBIT");
    y++;
    text(x, y++, DIM, w, "MECHANICS");
    for (int i = 0; i < OPTIONS; i++) {
        int sel = a->cursor == ROW_OPTIONS + i;
        text(x, y, sel ? BLUE : m->on[i] ? WHITE : DIM, 27, "%c [%c] %s",
             sel ? '>' : ' ', m->on[i] ? 'x' : ' ', option_labels[i].name);
        text(x + 28, y++, sel ? TEXT : DIM, w - 28, "%s", option_labels[i].help);
    }
    if (m->campaign) {
        y++;
        for (int i = 0; i < UPGRADES; i++, y++) {
            int sel = a->cursor == ROW_SHOP + i;
            text(x, y, sel ? BLUE : TEXT, 27, "%c %s", sel ? '>' : ' ', upgrade_labels[i].name);
            text(x + 28, y, DIM, w - 28, "%s  %s", c->have[i] ? "FITTED" : "2000",
                 upgrade_labels[i].help);
        }
        text(x, y++, ROW(ROW_SHOP + UPGRADES), "%c Repair the probe (%d)",
             MARK(ROW_SHOP + UPGRADES), REPAIR_COST);
        text(x, y++, ROW(ROW_SHOP + UPGRADES + 1), "%c Start the campaign over",
             MARK(ROW_SHOP + UPGRADES + 1));
    }
    y++;
    text(x, y++, TEXT, w, "up/down select   space toggle or buy   left/right change");
    int changed = !a->started || (a->over > 0 && a->setup.campaign)
                  || memcmp(m, &a->setup, sizeof *m);
    text(x, y, changed ? AMBER : TEXT, 40, "%s",
         !a->started ? "Enter  begin" : changed ? "Enter  fly these   Esc  discard"
                                                : "Enter  resume");
    text(x + 44, y++, GREEN, w - 44, "t  watch a tutorial flight");
#undef ROW
#undef MARK
}

void ui_draw(const App *a, int cols, int rows)
{
    W = cols > MAX_COLS ? MAX_COLS : cols;
    H = rows > MAX_ROWS ? MAX_ROWS : rows;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            screen[y][x] = (Cell){ ' ', TEXT, 0 };

    if (W < 90 || H < 30) {
        text(0, 0, AMBER, W, "APOGEE needs 90x30; this is %dx%d.", W, H);
        text(0, 1, TEXT, W, "Enlarge the window, or q to quit.");
        flush_screen();
        return;
    }

    static const int warps[] = { 1, 10, 60, 600, 3600, 21600 };
    char met[32];
    format_met(met, sizeof met, a->f.t);
    text(1, 0, BLUE, W, a->skip ? "APOGEE  SKIPPING AHEAD" : "APOGEE  MISSION CONTROL");
    text(27, 0, WHITE, W, "%s", met);
    text(45, 0, a->paused ? AMBER : TEXT, W, a->paused ? "HOLD" : "WARP %dx", warps[a->warp]);
    const char *goal = mission_goal[a->f.mission];
    int gx = W - (int)strlen(goal) - 2;
    text(gx > 58 ? gx : 58, 0, a->lesson && lessons[a->lesson - 1].look == LOOK_HEADER
         ? AMBER : DIM, W, "%s", goal);

    int side = 40, bottom = 10, main_h = H - 1 - bottom;
    int veh_h = main_h - 15;
    if (veh_h > 16)
        veh_h = 16;
    int look = a->lesson ? lessons[a->lesson - 1].look : LOOK_NONE;
    spotlight = look == LOOK_PLOT ? (Rect){ 0, 1, W - side, main_h }
              : look == LOOK_VEHICLE ? (Rect){ W - side, 1, side, veh_h }
              : look == LOOK_TELEMETRY ? (Rect){ W - side, 1 + veh_h, side, main_h - veh_h }
              : look == LOOK_PLAN ? (Rect){ 0, H - bottom, W / 2, bottom }
              : (Rect){ -1, -1, 0, 0 };
    draw_plot(a, (Rect){ 0, 1, W - side, main_h });
    draw_vehicle(a, (Rect){ W - side, 1, side, veh_h });
    draw_telemetry(a, (Rect){ W - side, 1 + veh_h, side, main_h - veh_h });
    draw_plan(a, (Rect){ 0, H - bottom, W / 2, bottom });
    if (a->lesson)
        draw_lesson(a, (Rect){ W / 2, H - bottom, W - W / 2, bottom });
    else
        draw_log(a, (Rect){ W / 2, H - bottom, W - W / 2, bottom });
    if (a->modal)
        draw_modal(a);
    flush_screen();
}
