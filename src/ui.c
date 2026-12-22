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

static void panel(Rect r, const char *title)
{
    for (int i = 1; i < r.w - 1; i++) {
        put(r.x + i, r.y, 0x2500, DIM);
        put(r.x + i, r.y + r.h - 1, 0x2500, DIM);
    }
    for (int j = 1; j < r.h - 1; j++) {
        put(r.x, r.y + j, 0x2502, DIM);
        put(r.x + r.w - 1, r.y + j, 0x2502, DIM);
    }
    put(r.x, r.y, 0x250c, DIM);
    put(r.x + r.w - 1, r.y, 0x2510, DIM);
    put(r.x, r.y + r.h - 1, 0x2514, DIM);
    put(r.x + r.w - 1, r.y + r.h - 1, 0x2518, DIM);
    text(r.x + 2, r.y, BLUE, r.w - 4, " %s ", title);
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
        circle(r, SX(ax), SY(ay), fmax(MOON_R * k, 2.5), GREEN, 2);
    }

    double px = SX(f->x), py = SY(f->y);
    int col = r.x + 1 + (int)lround(px) / 2, row = r.y + 1 + (int)lround(py) / 4;
    if (px >= 0 && py >= 0 && px < pw && py < ph)
        put(col, row, '@', WHITE);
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
        const Node *p = &b->n[s->a], *q = &b->n[s->b];
        double load = fabs(hypot(q->x - p->x, q->y - p->y) / s->rest - 1) / s->limit;
        unsigned c = load < 0.3 ? (p->part == PANEL_L || p->part == PANEL_R ? BLUE : TEXT)
                                : strain_colour(load);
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
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    int near_moon = hypot(f->x - mx, f->y - my) < MOON_SOI;
    double g = (burning(f) ? f->burns[0].throttle * ACCEL_MAX : 0) + drag_accel(f);

    text(x, y++, TEXT, w, "ALT  %-9s %12.0f km", near_moon ? "(MOON)" : "(EARTH)",
         near_moon ? moon_alt(f) : earth_alt(f));
    text(x, y++, TEXT, w, "VEL            %12.3f km/s", hypot(f->vx, f->vy));
    text(x, y++, f->dv_left < 500 ? AMBER : TEXT, w, "DV REMAINING   %12.0f m/s", f->dv_left);
    text(x, y++, TEXT, w, "LOAD           %12.1f m/s2", g);
    static const struct { const char *name; int part; } parts[] = {
        { "ARRAY PORT", PANEL_L }, { "ARRAY STBD", PANEL_R }, { "HIGH GAIN", DISH },
    };
    for (int i = 0; i < 3; i++) {
        if (!body_has(&a->body, parts[i].part)) {
            text(x, y++, RED, w, "%-14s         LOST", parts[i].name);
            continue;
        }
        double s = body_strain(&a->body, parts[i].part);
        if (s >= 1)
            text(x, y++, AMBER, w, "%-14s      DAMAGED", parts[i].name);
        else
            text(x, y++, strain_colour(s), w, "%-14s %9.0f %% lim", parts[i].name, s * 100);
    }
    y++;
    const Path *p = &a->path;
    text(x, y++, DIM, w, a->plan == PLAN_IDLE ? "PREDICTED" : "PREDICTED WITH DRAFT");
    int good = p->moon_alt >= FLYBY_LOW && p->moon_alt <= FLYBY_HIGH;
    text(x, y++, good ? GREEN : TEXT, w, "MOON CLOSEST   %12.0f km", p->moon_alt);
    char met[32];
    format_met(met, sizeof met, p->moon_t);
    text(x, y++, TEXT, w, "  AT           %15s", met);
    if (p->status == HIT_EARTH)
        text(x, y++, RED, w, "IMPACT / REENTRY: EARTH");
    else if (p->status == HIT_MOON)
        text(x, y++, RED, w, "IMPACT: MOON");
    else
        text(x, y++, p->perigee < ATMOSPHERE ? AMBER : TEXT, w, "EARTH LOWEST   %12.0f km", p->perigee);
}

void ui_poll(const App *a, const char *go[3], char why[3][64])
{
    const Burn *d = &a->draft;
    double queued = 0;
    for (int i = 0; i < a->f.nburn; i++)
        queued += a->f.burns[i].dv - a->f.burns[i].done;

    for (int i = 0; i < 3; i++)
        go[i] = "GO", why[i][0] = 0;
    if (a->path.status != FLYING) {
        go[0] = "NO-GO";
        snprintf(why[0], 64, "that trajectory ends in the ground");
    } else if (a->path.perigee < ATMOSPHERE) {
        go[0] = "NO-GO";
        snprintf(why[0], 64, "dips into the air at %.0f km", a->path.perigee);
    }
    if (d->throttle > 0.9) {
        go[1] = "NO-GO";
        snprintf(why[1], 64, "arrays will not take that load");
    } else if (d->throttle > 0.6) {
        snprintf(why[1], 64, "arrays will run close to limits");
    }
    if (d->dv + queued > a->f.dv_left) {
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
        text(x, y + 2, TEXT, w, "r  fly it again     q  leave the room");
    } else if (a->plan == PLAN_DRAFT) {
        format_met(met, sizeof met, d->t);
        text(x, y++, AMBER, w, "NEW BURN   %s  (in %.0f s)", met, d->t - a->f.t);
        text(x, y++, TEXT, w, "%-10s %6.0f m/s  throttle %3.0f%%  %4.0f s",
             mode_names[d->mode], d->dv, d->throttle * 100, d->dv / (d->throttle * ACCEL_MAX));
        y++;
        text(x, y++, DIM, w, "left/right 10s  a/d 1min  A/D 10min");
        text(x, y++, DIM, w, "up/down 1m/s    w/s 10    W/S 100");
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
            text(x, y++, i == 0 && burning(&a->f) ? AMBER : TEXT, w, "%s %-10s %5.0f m/s %3.0f%%",
                 met, mode_names[b->mode], b->dv - b->done, b->throttle * 100);
        }
        text(x, r.y + r.h - 3, DIM, w, "n new burn  x scrub last  Tab view  +/- zoom");
        text(x, r.y + r.h - 2, DIM, w, "space hold  ,/. warp  r restart  q quit");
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
    text(1, 0, BLUE, W, "APOGEE  MISSION CONTROL");
    text(27, 0, WHITE, W, "%s", met);
    text(45, 0, a->paused ? AMBER : TEXT, W, a->paused ? "HOLD" : "WARP %dx", warps[a->warp]);
    text(W - 50, 0, DIM, 49, "PASS THE MOON %.0f-%.0f km UP, ANTENNA INTACT", FLYBY_LOW, FLYBY_HIGH);

    int side = 40, bottom = 10, main_h = H - 1 - bottom;
    int veh_h = main_h - 15;
    if (veh_h > 16)
        veh_h = 16;
    draw_plot(a, (Rect){ 0, 1, W - side, main_h });
    draw_vehicle(a, (Rect){ W - side, 1, side, veh_h });
    draw_telemetry(a, (Rect){ W - side, 1 + veh_h, side, main_h - veh_h });
    draw_plan(a, (Rect){ 0, H - bottom, W / 2, bottom });
    draw_log(a, (Rect){ W / 2, H - bottom, W - W / 2, bottom });
    flush_screen();
}
