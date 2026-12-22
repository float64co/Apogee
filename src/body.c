#include <math.h>
#include <string.h>
#include "body.h"

#define SUBSTEP 0.001

static int add_node(Body *b, double x, double y, double m, int part)
{
    b->n[b->nn] = (Node){ .x = x, .y = y, .m = m, .part = part };
    return b->nn++;
}

static void add_spring(Body *b, int i, int j, double k, double limit)
{
    double mi = b->n[i].m, mj = b->n[j].m;
    double mu = mi * mj / (mi + mj);
    b->s[b->ns++] = (Spring){
        .a = i, .b = j, .k = k, .c = 2 * 0.08 * sqrt(k * mu), .limit = limit,
        .rest = hypot(b->n[i].x - b->n[j].x, b->n[i].y - b->n[j].y),
    };
}

/* A solar array: a two-rail truss reaching out from two bus nodes. */
static void add_boom(Body *b, int root_front, int root_back, double side, int part)
{
    int prev_f = root_front, prev_b = root_back;
    for (int i = 1; i <= 4; i++) {
        double y = side * (1.0 + 2.0 * i);
        int f = add_node(b, 0.5, y, 6, part);
        int r = add_node(b, -0.5, y, 6, part);
        add_spring(b, prev_f, f, 1.0e5, 0.065);
        add_spring(b, prev_b, r, 1.0e5, 0.065);
        add_spring(b, prev_f, r, 7.0e4, 0.09);
        add_spring(b, prev_b, f, 7.0e4, 0.09);
        add_spring(b, f, r, 7.0e4, 0.09);
        prev_f = f;
        prev_b = r;
    }
}

void body_init(Body *b)
{
    memset(b, 0, sizeof *b);
    int fl = add_node(b, 0.5, 1.0, 150, BUS);
    int bl = add_node(b, -0.5, 1.0, 150, BUS);
    int fr = add_node(b, 0.5, -1.0, 150, BUS);
    int br = add_node(b, -0.5, -1.0, 150, BUS);
    int nose = add_node(b, 1.8, 0, 100, BUS);
    int e1 = add_node(b, -1.6, 0.6, 80, ENGINE);
    int e2 = add_node(b, -1.6, -0.6, 80, ENGINE);
    int bus[] = { fl, bl, fr, br, nose, e1, e2 };
    for (int i = 0; i < 7; i++)
        for (int j = i + 1; j < 7; j++)
            add_spring(b, bus[i], bus[j], 3.0e5, 1.0);

    int mast = add_node(b, 3.6, 0, 8, DISH);
    int d1 = add_node(b, 4.4, 1.4, 4, DISH);
    int d2 = add_node(b, 4.4, -1.4, 4, DISH);
    add_spring(b, nose, mast, 3.0e4, 0.12);
    add_spring(b, fl, mast, 2.0e4, 0.15);
    add_spring(b, fr, mast, 2.0e4, 0.15);
    add_spring(b, mast, d1, 2.0e4, 0.15);
    add_spring(b, mast, d2, 2.0e4, 0.15);
    add_spring(b, nose, d1, 4.0e3, 0.2);
    add_spring(b, nose, d2, 4.0e3, 0.2);
    add_spring(b, d1, d2, 4.0e3, 0.2);

    add_boom(b, fl, bl, 1.0, PANEL_L);
    add_boom(b, fr, br, -1.0, PANEL_R);
    for (int i = 0; i < b->nn; i++)
        b->attached[i] = 1;
}

static void find_attached(Body *b)
{
    for (int i = 0; i < b->nn; i++)
        b->attached[i] = i == 0;
    for (int again = 1; again;) {
        again = 0;
        for (int i = 0; i < b->ns; i++) {
            Spring *s = &b->s[i];
            if (!s->broken && b->attached[s->a] != b->attached[s->b]) {
                b->attached[s->a] = b->attached[s->b] = 1;
                again = 1;
            }
        }
    }
}

/* Attitude control: take out the drift and spin of what is still attached. */
static void hold_attitude(Body *b)
{
    double m = 0, cx = 0, cy = 0, vx = 0, vy = 0, l = 0, in = 0;
    for (int i = 0; i < b->nn; i++) {
        Node *n = &b->n[i];
        if (!b->attached[i])
            continue;
        m += n->m;
        cx += n->m * n->x;
        cy += n->m * n->y;
        vx += n->m * n->vx;
        vy += n->m * n->vy;
    }
    cx /= m, cy /= m, vx /= m, vy /= m;
    for (int i = 0; i < b->nn; i++) {
        Node *n = &b->n[i];
        if (!b->attached[i])
            continue;
        double rx = n->x - cx, ry = n->y - cy;
        l += n->m * (rx * (n->vy - vy) - ry * (n->vx - vx));
        in += n->m * (rx * rx + ry * ry);
    }
    double w = l / in;
    for (int i = 0; i < b->nn; i++) {
        Node *n = &b->n[i];
        if (!b->attached[i])
            continue;
        n->vx += -vx + w * (n->y - cy);
        n->vy += -vy - w * (n->x - cx);
        n->x -= cx * 0.01;
        n->y -= cy * 0.01;
    }
}

static void substep(Body *b, double thrust, double drag)
{
    double fx[MAX_NODES] = {0}, fy[MAX_NODES] = {0};
    double mass = 0, engine_mass = 0, panel_mass = 0;
    for (int i = 0; i < b->nn; i++) {
        if (!b->attached[i])
            continue;
        int p = b->n[i].part;
        mass += b->n[i].m;
        if (p == ENGINE)
            engine_mass += b->n[i].m;
        if (p == PANEL_L || p == PANEL_R)
            panel_mass += b->n[i].m;
    }

    /* We sit in the frame of the centre of mass: the push (on the engine) and
     * the drag (mostly on the arrays) act where they act, and every node
     * feels the opposite of the average. */
    double net = 0;
    for (int i = 0; i < b->nn; i++) {
        Node *n = &b->n[i];
        if (!b->attached[i])
            continue;
        double f = 0;
        if (n->part == ENGINE)
            f += thrust * mass * n->m / engine_mass;
        if ((n->part == PANEL_L || n->part == PANEL_R) && panel_mass > 0)
            f -= drag * mass * n->m / panel_mass;
        else if (panel_mass <= 0)
            f -= drag * n->m;
        fx[i] += f;
        net += f;
    }
    for (int i = 0; i < b->nn; i++)
        if (b->attached[i])
            fx[i] -= net * b->n[i].m / mass;
    if (b->folded)
        for (int i = 0; i < b->nn; i++)
            if (b->n[i].part == PANEL_L || b->n[i].part == PANEL_R)
                fx[i] = 0;

    int snapped = 0;
    for (int i = 0; i < b->ns; i++) {
        Spring *s = &b->s[i];
        if (s->broken)
            continue;
        Node *p = &b->n[s->a], *q = &b->n[s->b];
        double dx = q->x - p->x, dy = q->y - p->y, len = hypot(dx, dy);
        if (len < 1e-9)
            continue;
        if (fabs(len / s->rest - 1) > s->limit) {
            s->broken = snapped = 1;
            continue;
        }
        double ux = dx / len, uy = dy / len;
        double rate = (q->vx - p->vx) * ux + (q->vy - p->vy) * uy;
        double f = s->k * (len - s->rest) + s->c * rate;
        fx[s->a] += f * ux;
        fy[s->a] += f * uy;
        fx[s->b] -= f * ux;
        fy[s->b] -= f * uy;
    }
    for (int i = 0; i < b->nn; i++) {
        Node *n = &b->n[i];
        n->vx += fx[i] / n->m * SUBSTEP;
        n->vy += fy[i] / n->m * SUBSTEP;
        n->x += n->vx * SUBSTEP;
        n->y += n->vy * SUBSTEP;
    }
    if (snapped)
        find_attached(b);
}

void body_snap(Body *b, int spring)
{
    b->s[spring].broken = 1;
    find_attached(b);
}

void body_toughen(Body *b)
{
    for (int i = 0; i < b->ns; i++)
        b->s[i].limit = 100;
}

void body_run(Body *b, double dt, double thrust, double drag)
{
    int steps = (int)(dt / SUBSTEP + 0.5);
    for (int i = 0; i < steps; i++) {
        substep(b, thrust, drag);
        if (i % 10 == 0)
            hold_attitude(b);
    }
}

double body_strain(const Body *b, int part)
{
    double worst = 0;
    for (int i = 0; i < b->ns; i++) {
        const Spring *s = &b->s[i];
        const Node *p = &b->n[s->a], *q = &b->n[s->b];
        if (p->part != part && q->part != part)
            continue;
        if (s->broken)
            return 1;
        double v = fabs(hypot(q->x - p->x, q->y - p->y) / s->rest - 1) / s->limit;
        if (v > worst)
            worst = v;
    }
    return worst > 1 ? 1 : worst;
}

int body_has(const Body *b, int part)
{
    for (int i = 0; i < b->nn; i++)
        if (b->n[i].part == part && !b->attached[i])
            return 0;
    return 1;
}
