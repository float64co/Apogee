#include <math.h>
#include "game.h"

const Label option_labels[OPTIONS] = {
    { "Structural damage", "Booms snap under load. The probe can burn up." },
    { "Imperfect engine", "Burns come out slightly off. Plan corrections." },
    { "Tracking noise", "Predictions start rough after each burn." },
    { "Signal delay", "Exaggerated: commands take 21 min at the Moon." },
    { "Far-side blackout", "No commands or telemetry behind the Moon." },
    { "Failures", "A stuck thruster, a leak or a cracked boom." },
    { "Battery power", "Stowed or lost arrays drain a 2 hour battery." },
    { "Events", "Debris to dodge and solar storms to sit out." },
    { "Bonus targets", "A drifting tank, a low skim, a far-side photo." },
};

const Label mission_labels[MISSIONS] = {
    { "LUNAR FLYBY", "Skim past the Moon and carry on." },
    { "FREE RETURN", "Round the Moon and home into the entry corridor." },
    { "LUNAR CAPTURE", "Brake into orbit around the Moon." },
    { "GRAND SLINGSHOT", "Escape on less fuel than a direct burn needs." },
    { "AEROBRAKE", "Shed a high orbit using the atmosphere." },
};

const char *mission_goal[MISSIONS] = {
    "PASS 100-5000 km OVER THE MOON",
    "VISIT MOON, ENTER WITH PERIGEE 0-110 km",
    "LUNAR ORBIT, PERI >50 APO <20000 km",
    "ESCAPE THE EARTH-MOON SYSTEM",
    "APOGEE <10000 km, PERIGEE >130 km",
};

void mission_setup(Flight *f, int mission)
{
    flight_init(f);
    f->mission = mission;
    if (mission == CAPTURE)
        f->budget = 4200;
    else if (mission == SLINGSHOT)
        f->budget = 3180;       /* leaving unaided costs about 3200 */
    else if (mission == AEROBRAKE) {
        f->budget = 150;
        /* At the top of a 300 x 100000 km orbit. */
        double ra = EARTH_R + 100000, rp = EARTH_R + 300;
        f->x = -ra;
        f->y = 0;
        f->vx = 0;
        f->vy = -sqrt(2 * EARTH_MU * rp / (ra * (ra + rp)));
        f->moon_phase = 0.3;
    }
    f->dv_left = f->budget;
}

static double random_unit(Gremlins *g)     /* 0..1 */
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 7;
    g->rng ^= g->rng << 17;
    return (g->rng >> 11) * (1.0 / 9007199254740992.0);
}

static double normal(Gremlins *g)
{
    double a = sqrt(-2 * log(random_unit(g) + 1e-12));
    return a * cos(6.283185307 * random_unit(g));
}

void gremlins_init(Gremlins *g, unsigned long long seed)
{
    *g = (Gremlins){ .rng = seed * 2654435761ULL + 1, .tracked_at = -1e9,
                     .battery = 1, .first_burn = -1, .sharpness = 1 };
    for (int i = 0; i < 8; i++)
        random_unit(g);
}

double correction_dv(const Flight *f, const Gremlins *g)
{
    return g->first_burn < 0 ? 0 : fmax(0, f->budget - f->dv_left - g->first_burn);
}

int mission_result(const Flight *f, const Gremlins *g)
{
    double r = hypot(f->x, f->y), ma = moon_alt(f), peri, apo;

    switch (f->mission) {
    case FLYBY:
        return f->moon_best >= FLYBY_LOW && f->moon_best <= FLYBY_HIGH && ma > MOON_SOI;
    case FREE_RETURN:
        if (f->moon_best > 15000 || earth_alt(f) > ATMOSPHERE
            || f->x * f->vx + f->y * f->vy >= 0)
            return 0;
        orbit_shape(EARTH_MU, f->x, f->y, f->vx, f->vy, &peri, &apo);
        if (peri < EARTH_R || peri > EARTH_R + 110)
            return 0;
        return correction_dv(f, g) <= CORRECTION_LIMIT ? 1 : -1;
    case CAPTURE: {
        double rx, ry, vx, vy;
        if (ma > MOON_SOI || burning(f))
            return 0;
        moon_relative(f, &rx, &ry, &vx, &vy);
        orbit_shape(MOON_MU, rx, ry, vx, vy, &peri, &apo);
        return apo > 0 && peri > MOON_R + 50 && apo < MOON_R + 20000;
    }
    case SLINGSHOT:
        return r > 1.5 * MOON_D && ma > MOON_SOI
            && (f->vx * f->vx + f->vy * f->vy) / 2 - EARTH_MU / r > 0;
    case AEROBRAKE:
        if (burning(f) || earth_alt(f) < ATMOSPHERE)
            return 0;
        orbit_shape(EARTH_MU, f->x, f->y, f->vx, f->vy, &peri, &apo);
        return apo > 0 && apo < EARTH_R + 10000 && peri > EARTH_R + 130;
    }
    return 0;
}

void on_ignition(const Setup *s, Gremlins *g, Flight *f)
{
    Burn *b = &f->burns[0];
    if (s->on[OPT_ENGINE] && !b->started) {
        b->err = 0.003 * normal(g);
        b->skew = 0.004 * normal(g);
    }
    b->started = 1;
}

void on_cutoff(const Setup *s, Gremlins *g, Flight *f)
{
    if (g->first_burn < 0) {
        g->first_burn = f->budget - f->dv_left;
        if (s->on[OPT_FAILURES])
            g->fault_at = f->t + 600 + random_unit(g) * 36000;
    }
    g->tracked_at = f->t;
    g->track[0] = 20 * normal(g);
    g->track[1] = 20 * normal(g);
    g->track[2] = 0.003 * normal(g);
    g->track[3] = 0.003 * normal(g);
}

/* Errors shrink as tracking data builds up. */
static double firmness(const Gremlins *g, double t)
{
    return 1 / sqrt(1 + fmax(0, t - g->tracked_at) / 1800);
}

double tracking_sigma(const Gremlins *g, double t)
{
    return 3 * firmness(g, t) * g->sharpness;
}

int gremlins_step(const Setup *s, Gremlins *g, Flight *f, double dt, int arrays)
{
    if (s->on[OPT_POWER]) {
        double sun = f->folded ? 0 : arrays / 2.0;
        g->battery += (sun > 0 ? sun : -1) * dt / BATTERY_SECONDS;
        g->battery = fmin(1, fmax(0, g->battery));
    }
    if (g->leak_until > f->t - dt)
        f->dv_left = fmax(0, f->dv_left - 40 * dt / 3600);
    if (!g->fault_at || g->fault || f->t < g->fault_at)
        return FAULT_NONE;
    g->fault = 1 + (int)(random_unit(g) * 3);
    if (g->fault > FAULT_CRACK)
        g->fault = FAULT_CRACK;
    if (g->fault == FAULT_THRUSTER)
        f->cap = 0.25;
    else if (g->fault == FAULT_LEAK)
        g->leak_until = f->t + 3 * 3600;
    return g->fault;
}

Flight ground_estimate(const Setup *s, const Gremlins *g, const Flight *f)
{
    Flight e = *f;
    /* The ground knows what was commanded, not how the engine strayed. */
    for (int i = 0; i < e.nburn; i++)
        e.burns[i].err = e.burns[i].skew = 0;
    if (s->on[OPT_TRACKING]) {
        double k = firmness(g, f->t) * g->sharpness;
        e.x += g->track[0] * k;
        e.y += g->track[1] * k;
        e.vx += g->track[2] * k;
        e.vy += g->track[3] * k;
    }
    return e;
}

double uplink_delay(const Setup *s, const Flight *f)
{
    return s->on[OPT_DELAY] ? hypot(f->x, f->y) / 300.0 : 0;
}

int occulted(const Flight *f)
{
    double mx, my;
    moon_pos(f, f->t, &mx, &my);
    double d2 = f->x * f->x + f->y * f->y;
    double k = (mx * f->x + my * f->y) / d2;    /* closest point on the line */
    if (k <= 0 || k >= 1)
        return 0;
    return hypot(mx - k * f->x, my - k * f->y) < MOON_R;
}

int mission_score(const Setup *s, const Flight *f, double health)
{
    int score = (int)(1000 * f->dv_left / f->budget + 500 * health);
    for (int i = 0; i < OPTIONS; i++)
        score += s->on[i] ? 250 : 0;
    return score;
}
