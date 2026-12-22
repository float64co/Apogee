# APOGEE

![APOGEE in the cislunar view, coasting to the Moon](screenshot.png)

A terminal mission control game. Fly a floppy spacecraft from low Earth orbit
past the Moon: real distances and gravity, and a probe built from springs that
bends when you fire the engine and breaks if you push it too hard.

    make && ./apogee
    ./apogee --help      # or --version
    make test

Plain C, no libraries beyond libm. Needs a 90x30 or larger terminal with
braille characters. It uses 24-bit colour where the terminal advertises it and
256 colours otherwise, including under GNU screen.

## Missions and mechanics

**New here?** Press `t` on the briefing to watch a whole flyby, one step at a
time.

The game opens on a briefing; `o` brings it back. Pick a mission and switch
each mechanic on or off. Changing anything restarts the flight.

| Mission | Goal |
|---------|------|
| Lunar flyby | pass 100 to 5000 km above the Moon |
| Free return | visit the Moon, then enter Earth's air with a perigee of 0 to 110 km, using at most 100 m/s after the first burn |
| Lunar capture | orbit the Moon: perilune over 50 km, apolune under 20000 km |
| Grand slingshot | escape the Earth-Moon system on 3180 m/s |
| Aerobrake | bring a 100000 km apogee under 10000 km, perigee over 130 km, on 150 m/s |

| Mechanic | Effect |
|----------|--------|
| Structural damage | booms snap, and more than 45 m/s2 of air load breaks the probe up (on by default) |
| Imperfect engine | each burn is a little off in strength and direction |
| Tracking noise | predictions start rough after a burn and firm up |
| Signal delay | commands take time to arrive; exaggerated to about 21 minutes at the Moon |
| Far-side blackout | no commands or telemetry behind the Moon |
| Failures | after the first burn: a stuck thruster, a leak or a cracked boom |
| Battery power | stowed or lost arrays drain a two hour battery |
| Events | debris to dodge and solar storms to fold the arrays for |
| Bonus targets | catch a drifting tank, skim under 200 km, photograph the far side |

**Campaign** (off by default) flies the five missions in order with one probe.
Damage carries over, a little unused fuel comes with you, and your score buys
repairs and upgrades. Progress is saved in `~/.apogee_campaign`.

The score counts fuel left, structure intact and mechanics switched on. The
goal of each mission also shows at the top of the screen.

The briefing also sets how you launch. From the parking orbit you are already
moving fast sideways, so paths curve round the Earth. **Straight up** starts you
on the pad instead: aim a heading, pick a speed, and a booster flies you out in
a near straight line without touching the probe's fuel. The Moon moves while you
travel, so aim ahead of it.

Press `n` to plot a burn. The clock holds while you do, and the amber path and
the telemetry show where it would take you. `Enter` polls the room, and `Enter`
again commits.

| Station | Checks |
|---------|--------|
| FIDO    | the trajectory: impact or atmosphere |
| GUIDO   | the load on the structure |
| EECOM   | that there is enough delta-v |

You may overrule any of them.

## Keys

| key | action |
|-----|--------|
| `n` | plot a new burn |
| `←` `→` / `a` `d` / `A` `D` | move ignition by 10 s / 1 min / 10 min |
| `↑` `↓` / `w` `s` / `W` `S` / `[` `]` | change delta-v by 1 / 10 / 100 / 0.1 m/s |
| `f` | fold or deploy the solar arrays |
| `o` | missions and mechanics |
| `j` | skip ahead to the next event |
| `m` | prograde, retrograde, radial out, radial in, left, right |
| `t` | throttle 25, 50, 75, 100% |
| `Enter` / `Esc` | poll and commit / go back |
| `x` | scrub the last burn in the plan |
| `space` | hold the clock |
| `,` `.` | time warp slower / faster |
| `Tab` | Earth, cislunar and Moon views |
| `+` `-` | zoom |
| `r` `q` | restart, quit |

## The structure

Higher throttle means a shorter burn and more load. At 50% the arrays flex
safely, at 75% they run close to their limits, and at 100% they snap. Skimming
the atmosphere will tear them off too.

## What is simplified

The Moon moves on a circle around a fixed Earth, everything is in one plane,
and the probe's attitude is held for you. Tides on a craft this small are tiny,
so they are left out.

## License

MIT, see [LICENSE](LICENSE).
