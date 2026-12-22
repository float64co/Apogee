#include <math.h>
#include <stdio.h>
#include <string.h>
#include "extras.h"

void events_init(Events *e, int targets, int mission)
{
    memset(e, 0, sizeof *e);
    if (targets && mission != AEROBRAKE)
        e->m[FARSIDE].state = e->m[SKIM].state = MARK_LIVE;
}

static double roll(Gremlins *g, double lo, double hi)
{
    g->rng ^= g->rng << 13;
    g->rng ^= g->rng >> 7;
    g->rng ^= g->rng << 17;
    return lo + (hi - lo) * ((g->rng >> 11) * (1.0 / 9007199254740992.0));
}

void events_schedule(Events *e, Gremlins *g, double now, int hazards, int targets)
{
    if (e->scheduled)
        return;
    e->scheduled = 1;
    if (hazards) {
        double t = now + roll(g, 6, 30) * 3600;
        e->m[DEBRIS] = (Mark){ .state = MARK_WAITING, .t_warn = t - 3 * 3600, .t = t };
        t = now + roll(g, 32, 50) * 3600;
        e->m[STORM] = (Mark){ .state = MARK_WAITING, .t_warn = t - 3600, .t = t };
    }
    if (targets) {
        double t = now + roll(g, 10, 24) * 3600;
        e->m[TANK] = (Mark){ .state = MARK_WAITING, .t_warn = now + 1800, .t = t,
                             .offset = roll(g, 250, 500) * (roll(g, 0, 1) < 0.5 ? -1 : 1) };
    }
}

double events_clip(const Events *e, double t, double h)
{
    for (int i = 0; i < MARKS; i++) {
        const Mark *m = &e->m[i];
        double next = m->state == MARK_WAITING ? m->t_warn
                    : m->state == MARK_LIVE ? m->t : 0;
        if (next > t + 1e-6)
            h = fmin(h, next - t);
    }
    return h;
}

/* Where the flight will be at time t. Returns 0 if it won't get there. */
static int position_at(const Flight *from, double t, Flight *out)
{
    *out = *from;
    for (int i = 0; i < 200000 && out->t < t - 1e-6; i++) {
        flight_step(out, t - out->t);
        if (out->status != FLYING)
            return 0;
    }
    return out->t >= t - 1e-3;
}

double events_miss(const Mark *m, const Flight *est)
{
    Flight p;
    if (m->state != MARK_LIVE || !position_at(est, m->t, &p))
        return -1;
    return hypot(p.x - m->x, p.y - m->y);
}

static int announce(Mark *m, int kind, const Flight *est)
{
    m->state = MARK_LIVE;
    if (kind == STORM)
        return 1;
    Flight p;
    if (!position_at(est, m->t, &p)) {
        m->state = MARK_OFF;
        return 0;
    }
    double v = hypot(p.vx, p.vy);
    m->x = p.x - p.vy / v * m->offset;
    m->y = p.y + p.vx / v * m->offset;
    return 1;
}

int events_step(Events *e, const Flight *f, const Flight *est, double dt)
{
    for (int i = 0; i < MARKS; i++) {
        Mark *m = &e->m[i];
        if (m->state == MARK_WAITING && f->t >= m->t_warn - 1e-6) {
            if (announce(m, i, est))
                return i;
        } else if (m->state != MARK_LIVE) {
            continue;
        } else if (i == DEBRIS || i == TANK) {
            if (f->t >= m->t - 1e-6) {
                double d = hypot(f->x - m->x, f->y - m->y);
                m->state = d < (i == DEBRIS ? DEBRIS_RADIUS : TANK_RADIUS)
                         ? MARK_HIT : MARK_MISSED;
                return i;
            }
        } else if (i == STORM) {
            if (f->t > m->t && !f->folded)
                e->exposed += fmin(dt, f->t - m->t);
            if (f->t >= m->t + STORM_LENGTH - 1e-6) {
                m->state = MARK_MISSED;     /* it has passed */
                return i;
            }
        } else if (i == FARSIDE) {
            if (moon_alt(f) < FARSIDE_ALT && occulted(f)) {
                m->state = MARK_HIT;
                return i;
            }
        } else if (i == SKIM && moon_alt(f) < SKIM_ALT && moon_alt(f) > 0) {
            m->state = MARK_HIT;
            return i;
        }
    }
    return -1;
}

int mission_hopeless(const Flight *f, const Gremlins *g)
{
    if (f->pad || f->status != FLYING)
        return 0;
    if (f->mission == FREE_RETURN && correction_dv(f, g) > CORRECTION_LIMIT)
        return 1;
    double r = hypot(f->x, f->y);
    double energy = (f->vx * f->vx + f->vy * f->vy) / 2 - EARTH_MU / r;
    /* Gone for good: far beyond the Moon and not coming back. */
    if (f->mission != SLINGSHOT && r > 2 * MOON_D && energy > 0
        && f->x * f->vx + f->y * f->vy > 0)
        return 1;
    if (f->dv_left > 5 || burning(f))
        return 0;
    /* Dry tanks: fly it out and see whether it gets there anyway. */
    Flight p = *f;
    p.nburn = 0;
    for (int i = 0; i < 100000 && p.status == FLYING && p.t < f->t + 30 * 86400; i++) {
        flight_step(&p, 900);
        if (mission_result(&p, g) == 1)
            return 0;
    }
    return 1;
}

const int campaign_order[MISSIONS] = { FLYBY, FREE_RETURN, CAPTURE, AEROBRAKE, SLINGSHOT };

const Label upgrade_labels[UPGRADES] = {
    { "Stiffer booms", "Arrays take 30% more load." },
    { "Bigger tank", "250 m/s extra, except on the slingshot." },
    { "Better tracking", "Tracking errors are halved." },
};

int campaign_damage(const Campaign *c)
{
    int n = 0;
    for (int i = 0; i < MAX_SPRINGS; i++)
        n += c->broken[i];
    return n;
}

int campaign_mission(const Campaign *c)
{
    return campaign_order[c->stage % MISSIONS];
}

void campaign_apply(const Campaign *c, Flight *f, Body *b)
{
    if (c->have[UP_BOOMS])
        for (int i = 0; i < b->ns; i++)
            b->s[i].limit *= 1.3;
    for (int i = 0; i < b->ns; i++)
        if (c->broken[i])
            body_snap(b, i);
    if (f->mission != SLINGSHOT) {
        double extra = c->bonus_dv + (c->have[UP_TANK] ? 250 : 0);
        f->budget += extra;
        f->dv_left += extra;
    }
}

void campaign_won(Campaign *c, const Flight *f, const Body *b, int score)
{
    c->stage++;
    c->credits += score;
    c->bonus_dv = (int)fmin(200, f->dv_left / 10);
    for (int i = 0; i < b->ns; i++)
        c->broken[i] = b->s[i].broken != 0;
}

int campaign_buy(Campaign *c, int upgrade)
{
    if (c->have[upgrade] || c->credits < UPGRADE_COST)
        return 0;
    c->credits -= UPGRADE_COST;
    c->have[upgrade] = 1;
    return 1;
}

int campaign_repair(Campaign *c)
{
    if (!campaign_damage(c) || c->credits < REPAIR_COST)
        return 0;
    c->credits -= REPAIR_COST;
    memset(c->broken, 0, sizeof c->broken);
    return 1;
}

int campaign_load(Campaign *c, const char *path)
{
    Campaign in = {0};
    char damage[MAX_SPRINGS + 1] = "";
    FILE *fp = fopen(path, "r");
    if (!fp)
        return 0;
    int got = fscanf(fp, "apogee 1 %d %d %d %d %d %d %200s", &in.stage, &in.credits,
                     &in.bonus_dv, &in.have[0], &in.have[1], &in.have[2], damage);
    fclose(fp);
    if (got != 7 || in.stage < 0 || in.credits < 0 || in.bonus_dv < 0 || in.bonus_dv > 200)
        return 0;
    for (int i = 0; i < MAX_SPRINGS && damage[i]; i++)
        in.broken[i] = damage[i] == '1';
    *c = in;
    return 1;
}

int campaign_save(const Campaign *c, const char *path)
{
    FILE *fp = fopen(path, "w");
    if (!fp)
        return 0;
    fprintf(fp, "apogee 1 %d %d %d %d %d %d ", c->stage, c->credits, c->bonus_dv,
            c->have[0], c->have[1], c->have[2]);
    for (int i = 0; i < MAX_SPRINGS; i++)
        fputc(c->broken[i] ? '1' : '0', fp);
    fputc('\n', fp);
    return fclose(fp) == 0;
}
