/* The mission control console, drawn with ANSI escapes and braille dots. */
#ifndef UI_H
#define UI_H

#include "body.h"
#include "extras.h"
#include "game.h"
#include "tutorial.h"

#define PATH_MAX_POINTS 8000
#define LOG_LINES 32
#define HORIZON (14 * 86400.0)

enum { VIEW_EARTH, VIEW_SYSTEM, VIEW_MOON, VIEWS };
enum { PLAN_IDLE, PLAN_DRAFT, PLAN_POLL };
/* Menu rows: campaign, mission, launch, mechanics, then the campaign shop. */
enum { ROW_CAMPAIGN, ROW_MISSION, ROW_LAUNCH, ROW_OPTIONS };
#define ROW_SHOP (ROW_OPTIONS + OPTIONS)
#define SHOP_ROWS (UPGRADES + 2)    /* upgrades, repair, start over */

typedef struct {
    double t[PATH_MAX_POINTS], x[PATH_MAX_POINTS], y[PATH_MAX_POINTS];
    int n;
    double moon_alt, moon_t;    /* closest predicted approach */
    double perigee;             /* lowest predicted altitude over Earth */
    int status;
    /* What the mission cares about; altitudes in km, negative if unknown. */
    double entry_peri;          /* free return: perigee at atmosphere entry */
    double pass_apo, pass_peri, pass_load;  /* orbit after the next air pass */
    double lunar_peri, lunar_apo;           /* capture */
    int lunar;                  /* 0 none, 1 bound, 2 flying past */
    double c3;                  /* slingshot: energy at the end, km^2/s^2 */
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
    Setup setup, menu;          /* in force, and being edited */
    Gremlins g;
    int modal, cursor, started;
    double fold_at;             /* when a fold command arrives, or 0 */
    int score;
    Events ev;
    Campaign camp;
    int skip;                   /* warping to the next event */
    int bonus;                  /* score from targets */
    double miss[2];             /* predicted miss: debris, tank; km */
    int lesson;                 /* tutorial step, from 1; 0 when not running */
    int typed, ready;           /* keys typed so far; waiting for Enter */
} App;

void ui_draw(const App *a, int cols, int rows);
void ui_poll(const App *a, const char *go[3], char why[3][64]);
void format_met(char *out, int size, double t);

#endif
