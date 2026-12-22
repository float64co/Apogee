#include "tutorial.h"

const Lesson lessons[] = {
    { LOOK_HEADER, UNTIL_TYPED, "", "",
      "You run mission control. The goal is\nalways shown top right: pass 100 to\n5000 km over the Moon.\nWe'll fly it together." },
    { LOOK_PLOT, UNTIL_TYPED, "", "",
      "The plot board. Earth is the circle,\n@ is your probe in a parking orbit,\nand the blue line is where it is\nheaded. Right now: round and round." },
    { LOOK_PLAN, UNTIL_TYPED, "\tn", "Tab, then n",
      "Tab to the cislunar view: Earth in\nthe middle, the Moon out on its orbit.\nThen n plots a burn: when, which way,\nhow hard. The clock holds meanwhile." },
    { LOOK_PLOT, UNTIL_TYPED, "DDDDddddd", "D x4, d x5",
      "Move the burn later: D is 10 minutes,\nd is 1. WHEN you fire sets which way\nthe orbit stretches. Watch the amber\npath swing round." },
    { LOOK_TELEMETRY, UNTIL_TYPED, "Wwwwww", "W, w x5",
      "Now strength: W is 100 m/s, w is 10.\nThe green + marks where the Moon will\nbe when we pass it. MOON CLOSEST turns\ngreen when the pass is in range." },
    { LOOK_PLAN, UNTIL_TYPED, "\r", "Enter",
      "Enter polls the room. FIDO checks the\npath, GUIDO the load on the arrays,\nEECOM the fuel. A NO-GO says why." },
    { LOOK_PLAN, UNTIL_TYPED, "\r", "Enter",
      "All stations are GO. Enter again\ncommits the burn to the flight plan." },
    { LOOK_VEHICLE, UNTIL_FLEXING, "j", "j (skip ahead)",
      "j skips the waiting. At ignition,\nwatch the probe: the engine pushes the\nbody and the arrays lag and bend.\nRed means about to snap. We use 50%\nthrottle to stay safe." },
    { LOOK_TELEMETRY, UNTIL_CUTOFF, "", "",
      "Speed climbs while delta-v (your fuel)\ndrains. PORT and STBD show how close\neach array is to breaking." },
    { LOOK_PLOT, UNTIL_TYPED, "", "",
      "Cutoff. We are on our way. The blue\nline is our path out to the green +,\nwhere we will meet the Moon." },
    { LOOK_PLOT, UNTIL_MOON, "j", "j",
      "Three days to cross. The Moon moves\nwhile we coast, which is why we aimed\nahead of it." },
    { LOOK_PLOT, UNTIL_PASS, "\tj", "Tab  j",
      "The Moon has us. Its own view shows\nhow its gravity bends the path." },
    { LOOK_TELEMETRY, UNTIL_WON, "j", "j",
      "That is closest approach: a clean\npass. Once we leave the Moon's pull,\nit counts." },
    { LOOK_NONE, UNTIL_TYPED, "", "",
      "That's a mission. Your turn: n, set\nthe time and strength, Enter, Enter.\nThe briefing (o) has more missions\nand harder mechanics." },
};

const int lesson_count = sizeof lessons / sizeof *lessons;
