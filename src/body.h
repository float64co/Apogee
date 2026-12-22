/* The probe as a soft body: point masses joined by damped springs, in its own
 * frame (metres). +x is the way the engine pushes. */
#ifndef BODY_H
#define BODY_H

#define MAX_NODES 64
#define MAX_SPRINGS 200

enum { BUS, ENGINE, PANEL_L, PANEL_R, DISH };

typedef struct {
    double x, y, vx, vy, m;
    int part;
} Node;

typedef struct {
    int a, b;
    double rest, k, c, limit;   /* limit: strain that snaps it */
    int broken;
} Spring;

typedef struct {
    Node n[MAX_NODES];
    Spring s[MAX_SPRINGS];
    int nn, ns;
    int attached[MAX_NODES];    /* still connected to the bus */
    int folded;                 /* arrays stowed: they carry no load */
} Body;

void body_init(Body *b);
/* Break one spring. */
void body_snap(Body *b, int spring);
/* Make nothing breakable. */
void body_toughen(Body *b);
/* Run for dt seconds with thrust and drag, both in m/s^2. */
void body_run(Body *b, double dt, double thrust, double drag);
/* Worst strain as a fraction of the breaking strain, 0..1, for one part. */
double body_strain(const Body *b, int part);
int body_has(const Body *b, int part);  /* 1 if the part is whole */

#endif
