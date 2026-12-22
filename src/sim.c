#include <math.h>
#include "sim.h"

const char *mode_names[MODES + 1] = { "PROGRADE", "RETROGRADE", "RADIAL OUT", "RADIAL IN", "LEFT", "RIGHT", "LAUNCH" };

#define DRAG_AREA 0.04          /* Cd * A / m, m^2 per kg */
#define DRAG_AREA_FOLDED 0.015

void flight_init(Flight *f)
{
    *f = (Flight){0};
    f->moon_phase = 2.2;
    /* Start in a parking orbit on the side of the Earth facing the Moon. */
    double r = EARTH_R + 300.0, v = sqrt(EARTH_MU / r);
    f->x = r * cos(f->moon_phase);
    f->y = r * sin(f->moon_phase);
    f->vx = -v * sin(f->moon_phase);
    f->vy = v * cos(f->moon_phase);
    f->dv_left = f->budget = DV_BUDGET;
    f->cap = 1;
    f->moon_best = 1e9;
}

void flight_pad(Flight *f, double aim)
{
    f->pad = 1;
    f->x = EARTH_R * cos(aim);
    f->y = EARTH_R * sin(aim);
    f->vx = f->vy = 0;
}

static double moon_rate(void)
{
    return sqrt(EARTH_MU / (MOON_D * MOON_D * MOON_D));
}

void moon_pos(const Flight *f, double t, double *x, double *y)
{
    double a = f->moon_phase + moon_rate() * t;
    *x = MOON_D * cos(a);
    *y = MOON_D * sin(a);
}

double earth_alt(const Flight *f)
{
    return hypot(f->x, f->y) - EARTH_R;
}

double moon_alt(const Flight *f)
{
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    return hypot(f->x - mx, f->y - my) - MOON_R;
}

int burning(const Flight *f)
{
    return f->status == FLYING && !f->pad && f->nburn > 0 && f->t >= f->burns[0].t - 1e-6
        && f->dv_left > 1e-6;
}

int flight_add_burn(Flight *f, Burn b)
{
    if (f->nburn >= MAX_BURNS)
        return 0;
    int i = f->nburn++;
    while (i > 0 && f->burns[i - 1].t > b.t) {
        f->burns[i] = f->burns[i - 1];
        i--;
    }
    f->burns[i] = b;
    return 1;
}

void thrust_dir(const Flight *f, int mode, double *ux, double *uy)
{
    /* Directions are relative to whichever body we are closest to in pull. */
    double rx = f->x, ry = f->y, vx = f->vx, vy = f->vy;
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    if (hypot(f->x - mx, f->y - my) < MOON_SOI) {
        double w = moon_rate();
        rx -= mx;
        ry -= my;
        vx -= -w * my;
        vy -= w * mx;
    }
    if (mode == PROGRADE || mode == RETROGRADE) {
        double n = hypot(vx, vy), s = mode == PROGRADE ? 1 : -1;
        *ux = s * vx / n;
        *uy = s * vy / n;
    } else if (mode == LEFT || mode == RIGHT) {
        double n = hypot(vx, vy), s = mode == LEFT ? 1 : -1;
        *ux = -s * vy / n;
        *uy = s * vx / n;
    } else {
        double n = hypot(rx, ry), s = mode == RADIAL_OUT ? 1 : -1;
        *ux = s * rx / n;
        *uy = s * ry / n;
    }
}

void moon_relative(const Flight *f, double *rx, double *ry, double *vx, double *vy)
{
    double mx, my, w = moon_rate();
    moon_pos(f, f->t, &mx, &my);
    *rx = f->x - mx;
    *ry = f->y - my;
    *vx = f->vx + w * my;
    *vy = f->vy - w * mx;
}

void orbit_shape(double mu, double rx, double ry, double vx, double vy,
                 double *peri, double *apo)
{
    double r = hypot(rx, ry), e = (vx * vx + vy * vy) / 2 - mu / r;
    double h = rx * vy - ry * vx;
    double ecc = sqrt(fmax(0, 1 + 2 * e * h * h / (mu * mu)));
    *peri = h * h / mu / (1 + ecc);
    *apo = e < 0 ? -mu / (2 * e) * (1 + ecc) : -1;
}

double drag_accel(const Flight *f)
{
    double h = earth_alt(f);
    if (h > ATMOSPHERE)
        return 0;
    double rho = 1.225 * exp(-h / 7.2);         /* kg/m^3 */
    double v = hypot(f->vx, f->vy) * 1000.0;    /* m/s */
    return 0.5 * rho * v * v * (f->folded ? DRAG_AREA_FOLDED : DRAG_AREA);
}

/* d(state)/dt for state = {x, y, vx, vy} at time t. */
static void deriv(const Flight *f, double t, const double s[4], double out[4])
{
    double mx, my;
    moon_pos(f, t, &mx, &my);
    double r = hypot(s[0], s[1]);
    double dx = s[0] - mx, dy = s[1] - my, d = hypot(dx, dy);
    double ax = -EARTH_MU * s[0] / (r * r * r) - MOON_MU * dx / (d * d * d);
    double ay = -EARTH_MU * s[1] / (r * r * r) - MOON_MU * dy / (d * d * d);

    Flight at = *f;
    at.t = t;
    at.x = s[0];
    at.y = s[1];
    at.vx = s[2];
    at.vy = s[3];
    if (burning(f)) {
        const Burn *b = &f->burns[0];
        double ux, uy, a = fmin(b->throttle, f->cap) * ACCEL_MAX * (1 + b->err) / 1000.0;
        thrust_dir(&at, b->mode, &ux, &uy);
        ax += a * (ux * cos(b->skew) - uy * sin(b->skew));
        ay += a * (ux * sin(b->skew) + uy * cos(b->skew));
    }
    double drag = drag_accel(&at) / 1000.0, v = hypot(s[2], s[3]);
    if (drag > 0 && v > 0) {
        ax -= drag * s[2] / v;
        ay -= drag * s[3] / v;
    }
    out[0] = s[2];
    out[1] = s[3];
    out[2] = ax;
    out[3] = ay;
}

static void pop_burn(Flight *f)
{
    for (int i = 1; i < f->nburn; i++)
        f->burns[i - 1] = f->burns[i];
    f->nburn--;
}

/* Waiting on the ground; when the time comes, the booster does the climb. */
static void pad_step(Flight *f, double max_h)
{
    const Burn *b = &f->burns[0];
    int due = f->nburn && b->mode == LAUNCH;
    if (due && f->t >= b->t - 1e-6) {
        double a = b->aim + b->skew / 2, r = EARTH_R + LAUNCH_ALT;
        double v = b->dv * (1 + b->err / 10) / 1000.0;
        f->x = r * cos(a);
        f->y = r * sin(a);
        f->vx = v * cos(a);
        f->vy = v * sin(a);
        f->pad = 0;
        pop_burn(f);
        return;
    }
    double h = fmin(max_h, 900);
    if (due)
        h = fmin(h, b->t - f->t);
    f->t += h;
}

static double step_size(const Flight *f)
{
    double r = hypot(f->x, f->y);
    double d = moon_alt(f) + MOON_R;
    double h = 0.03 * sqrt(r * r * r / EARTH_MU);
    double hm = 0.03 * sqrt(d * d * d / MOON_MU);
    if (hm < h)
        h = hm;
    if (earth_alt(f) < ATMOSPHERE + 80 && h > 1.0)
        h = 1.0;
    return h < 0.05 ? 0.05 : h > 900 ? 900 : h;
}

void flight_step(Flight *f, double max_h)
{
    if (f->status != FLYING || max_h <= 0)
        return;
    if (f->pad) {
        pad_step(f, max_h);
        return;
    }
    double h = step_size(f);
    if (h > max_h)
        h = max_h;

    int thrusting = burning(f);
    if (thrusting) {
        Burn *b = &f->burns[0];
        double a = fmin(b->throttle, f->cap) * ACCEL_MAX;
        double left = fmin(b->dv - b->done, f->dv_left);
        h = fmin(h, fmin(0.5, left / a));
    } else if (f->nburn && f->burns[0].t > f->t) {
        h = fmin(h, f->burns[0].t - f->t);      /* land exactly on ignition */
    }
    if (h < 1e-9)
        h = 1e-9;

    double s[4] = { f->x, f->y, f->vx, f->vy }, k[4][4], tmp[4];
    static const double at[4] = { 0, 0.5, 0.5, 1 };
    for (int i = 0; i < 4; i++) {
        for (int j = 0; j < 4; j++)
            tmp[j] = s[j] + (i ? at[i] * h * k[i - 1][j] : 0);
        deriv(f, f->t + at[i] * h, tmp, k[i]);
    }
    for (int j = 0; j < 4; j++)
        s[j] += h / 6 * (k[0][j] + 2 * k[1][j] + 2 * k[2][j] + k[3][j]);
    f->x = s[0];
    f->y = s[1];
    f->vx = s[2];
    f->vy = s[3];
    f->t += h;

    if (thrusting) {
        Burn *b = &f->burns[0];
        double used = fmin(b->throttle, f->cap) * ACCEL_MAX * h;
        b->done += used;
        f->dv_left -= used;
        if (b->done >= b->dv - 1e-6 || f->dv_left <= 1e-6) {
            pop_burn(f);
        }
    }

    double ma = moon_alt(f);
    if (ma < f->moon_best)
        f->moon_best = ma;
    if (ma <= 0)
        f->status = HIT_MOON;
    else if (earth_alt(f) <= 40)    /* nothing this flimsy survives lower */
        f->status = HIT_EARTH;
}
