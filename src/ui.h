/* The mission control console, drawn with ANSI escapes and braille dots. */
#ifndef UI_H
#define UI_H

#include "body.h"
#include "sim.h"

#define PATH_MAX_POINTS 8000
#define LOG_LINES 32
#define HORIZON (7 * 86400.0)

enum { VIEW_EARTH, VIEW_SYSTEM, VIEW_MOON, VIEWS };
enum { PLAN_IDLE, PLAN_DRAFT, PLAN_POLL };

typedef struct {
    double t[PATH_MAX_POINTS], x[PATH_MAX_POINTS], y[PATH_MAX_POINTS];
    int n;
    double moon_alt, moon_t;    /* closest predicted approach */
    double perigee;             /* lowest predicted altitude over Earth */
    int status;
} Path;

typedef struct {
    Flight f;
    Body body;
    Path path;
    Burn draft;
    int plan, view, warp, paused, over;
    double zoom;
    char log[LOG_LINES][100];
    int nlog;
} App;

void ui_draw(const App *a, int cols, int rows);
void ui_poll(const App *a, const char *go[3], char why[3][64]);
void format_met(char *out, int size, double t);

#endif
