# APOGEE

A terminal mission control game. Fly a floppy spacecraft from low Earth orbit
past the Moon: real distances and gravity, and a probe built from springs that
bends when you fire the engine and breaks if you push it too hard.

    make && ./apogee
    make test

Plain C, no libraries beyond libm. Needs a 90x30 or larger terminal with
braille characters. It uses 24-bit colour where the terminal advertises it and
256 colours otherwise, including under GNU screen.

## The mission

Pass 100 to 5000 km above the Moon with the high gain antenna still attached,
then leave its sphere of influence.

Press `n` to plot a burn. The clock holds while you do, and the amber path and
the telemetry show where it would take you. Watch `MOON CLOSEST`: it turns
green when the pass is good. `Enter` polls the room, and `Enter` again commits.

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
| `↑` `↓` / `w` `s` / `W` `S` | change delta-v by 1 / 10 / 100 m/s |
| `m` | prograde, retrograde, radial out, radial in |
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
