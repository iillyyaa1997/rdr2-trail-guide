# Trail Guide

An autopilot for Red Dead Redemption 2 story mode. Put a waypoint on the map, press one button, and Arthur gets there
by himself: on horseback, on foot or driving a wagon. You get the reins back on arrival, when danger shows up, or the
moment you move the stick yourself.

## Controls

| | Gamepad | Keyboard |
|---|---|---|
| Start / stop | D-pad down twice | K |
| Next speed (while it runs) | D-pad right | L |
| Take over | move the left stick | W / A / S / D |

On horseback and in a wagon the route is the game's own red GPS line, the same roads and turns; where the line ends
short of the waypoint, the last stretch goes across country around obstacles. At the gallop step the horse still
trots on bends and through woods; the fourth step, flat out, spurs the horse to its top speed and keeps it on bends,
slowing only for something solid straight ahead and while the horse is out of breath.

Speeds: walk, trot, gallop, flat out on horseback; walk, run, sprint on foot; slow, medium, fast in a wagon. All buttons, keys
and speeds are in `TrailGuide.ini`.

## It stops by itself when

- you arrive (the waypoint is cleared, like the game does);
- someone attacks you, a predator comes within 35 m, you or the horse get hurt;
- you fall off the horse or leave the wagon;
- the waypoint is removed;
- it cannot get through for a while.

The game's cinematic camera works while it runs (or set `CinematicCamera=1` to turn it on automatically).

## Notes

- Horses and wagons are steered through the left stick: the game ignores scripted travel tasks for a horse the player
  rides. With a gamepad the mod replaces the stick values the game reads through XInput, only while the autopilot runs.
- The route is the game's GPS line, read point by point (`GpsLine=1`); on foot, and where there is no line, the mod
  finds its own way: roads where they head your way, across country around obstacles elsewhere. At speed on rough
  ground Arthur can still fall off; the autopilot then stops.
- Tested on RDR2 1.0.1491.50 (Steam).

## Install

Needs ScriptHookRDR2 (Alexander Blade). Copy `TrailGuide.asi` and `TrailGuide.ini` next to `RDR2.exe`.

## Build

`./build.sh` (clang-cl + lld-link in Docker, MS CRT/SDK via xwin) gives `out/TrailGuide.asi`; `TEST=1 ./build.sh`
gives a build with test hooks read from `TrailGuide.test`.

## License

MIT
