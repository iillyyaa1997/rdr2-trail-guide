# Changelog

## 0.1.8 — 2026-11-24
- Flat out finds the horse's fastest spur rhythm by itself: near top speed it tries a press every 120, 170, 240, 330
  and 450 ms (fast mashing included, the press shortened to half the period) for 4 s each and keeps the fastest for the ride (FlatOutSpurMs=0, the default; a number fixes it). In play
  (25.11) the search picked every 170 ms: 12.5 m/s, up to 12.9 (every 450 ms 11.85; single taps every 0.9 s 10.0).
- Traffic: riders, wagons, walkers and animals on the way. Every 0.1 s the autopilot works out where each one will be
  when the horse meets it — from both speeds, placed along the path (the GPS line ahead), so one round a bend or up a
  climbing road counts too — and picks a lane beside the path that passes everything with room to spare. The horse
  moves over early and smoothly, keeps that lane (and that side) until the other is passed, then comes back; it keeps
  its pace whenever the lane can be reached in time. It slows only as far as a swerve still needs (flat out to a gallop,
  then a trot); the brake (the horse's stop, RB on a pad) only when the bodies would actually touch and there is still
  time for it to matter — not for someone passing close, not in the last half second. Against an oncoming rider a
  slower horse sidesteps slower, so it swerves first. The gap kept grows with speed and with how unpredictable the
  other is (people and animals more than riders and wagons); a wagon's team counts as part of the wagon; three or more
  near the path keep it to a gallop for a few seconds; at most 3.5 m off the path. Flat out ran into a rider twice in
  play (25.11); the first version dropped to a trot or a walk with the brake for anyone in a wide corridor ahead,
  which cost the whole flat out for a man standing by the road. In the test window two oncoming riders on the middle
  of the road were passed at 12–13 m/s without slowing; a busy stretch (two riders, then a wagon) at 6–11 m/s.
- The look-ahead ray runs along the path (not the horse's nose) and only as far as the path runs straight, sees trees,
  rocks, fences and buildings (people, horses and wagons are the traffic's), and drops to a gallop for something
  more than 1.6 s off, a trot only nearer.
- With no waypoint on the map the autopilot follows the route the game draws for a job (a prisoner to the sheriff, a
  mission point) to its end; a waypoint set on the way takes over, and the route vanishing (the job done) stops it.
- A fourth speed on horseback, flat out: the reins spur the horse up to what it can do (HorseGaits 4th value, 13 m/s)
  and do not slow to a trot on bends or among trees — only the look-ahead still slows it for something solid straight
  ahead; the last 100 m and stretches with no path stay at a trot. D-pad right / L now goes walk → trot → gallop → flat
  out → walk on horseback.
- Flat out watches the horse's stamina: below a quarter (FlatOutStaminaLow) it gallops until the stamina is back over
  60 % (FlatOutStaminaBack) — an emptied horse slows hard and can throw Arthur.
- Flat out spurs about once per gallop stride: a press every 0.45 s while the horse is below its top speed, no
  longer waiting for the speed to stop rising (one tap every 0.9 s topped out at 10 m/s). Players report that a tap
  on every stride is the fastest a pad rider gets (FlatOutSpurMs, FlatOutPressMs; FlatOutHold=1 holds the button
  between the presses instead). The log notes the best speed of each ride.

## 0.1.7 — 2026-11-22
- Follows the game's own GPS line: the horse (or the team) rides the red route to the waypoint point by point — the
  same roads, bends and turns (GpsLine=1). The game gives the point of its route closest to any spot; the mod walks
  the route ahead of Arthur in 12 m steps and walks it again when the game draws a new route.
- The invisible pacer cart is gone (RoadPacer): on 22.11 it no longer set off at all and the horse went straight.
- Where the line ends short of the waypoint (a waypoint off the road) the last stretch goes in legs as before.
- Test rides 22.11: west of Valentine → Mount Hagen in 4 min 11 s (a winding mountain trail; 30 m steps cut its bends and
  stood the horse against a rock, 12 m steps did not), Valentine → Cornwall Kerosene & Tar in 2.5 min at the gallop.

## 0.1.6 — 2026-11-20
- Smoother at speed: started at a trot or a gallop the horse keeps that pace; a horse a little faster than the chosen
  gait is no longer reined in (letting the stick go jerked it like a collision); the look-ahead ray at chest height
  ignores ground that faces up and lets the stick go only for something about a second away.
- Buttons count only in free play: not in the pause menu, a UI menu (the cooking list, the satchel, a shop), without
  control or in a scene (two presses of D-pad down in the cooking menu started the autopilot on 19.11). Presses in a
  menu do not pair with later ones.

## 0.1.5 — 2026-11-19
- Start/stop: a double press of D-pad down (one press still shows the cores); TogglePresses / TogglePressGapMs.
- Roads like the GPS line: an invisible cart driven by the game's own driver goes ahead along the road route to the
  waypoint and the horse (or the team) follows its track (RoadPacer=1). It starts only on a main road, keeps the road
  network up to the waypoint loaded, waits when Arthur falls behind, and hands over to the old way 150 m before the
  waypoint or when it gets stuck; off its track the horse takes a path to it.
- Test rides 19.11: Valentine → Emerald Ranch at a gallop 4.5 min and Emerald Ranch → Valentine at a trot 8.8 min, the
  whole way behind the cart on the road, no detours.

## 0.1.2 — 2026-11-18
- Notices show: «Автопилот: …» never appeared before (the game's help-text call threw on short buffers).
- A scared horse ends the autopilot at once («конь испугался — поводья у тебя») instead of being steered back; that
  spin threw Arthur twice near Saint Denis. The horse may not buck Arthur off while it rides (NoBucking).
- Look-ahead: a ray ahead of the horse or the team (up to ~2 s of travel) slows it before trees, fences, rocks, wagons.
- Speed: a tap only when the last one stopped adding speed; too fast = the stick let go for a moment.
- A wagon off the road goes slowly (one tipped on a bank).
- Test rounds 18.11: Valentine → Emerald gallop, Strawberry → Valentine gallop, forest gallop and trot, town walk and
  run, field sprint, road wagon 1.5 km arrived; Emerald → Saint Denis stops on a spook instead of a fall.

## 0.1.1 — 2026-11-18
- Follows roads: legs along the game's road network while a road near Arthur heads toward the waypoint, across country
  otherwise (FollowRoads, RoadReach). Test ride Strawberry → Dakota River, 1385 m at the gallop step: 9.5 min, no falls,
  a few detours (before roads and the careful gallop the same route threw Arthur 3 times).
- Paths are cut for the horse's body first, for Arthur after two misses; a trot when no path is found.
- The next leg starts at about two thirds of the current one.
- The last 100 m before the waypoint at a trot.
- Careful gallop: at the gallop step the horse still trots on bends and where the path winds through trees or rocks (a
  gallop through woods threw Arthur against a tree in a test ride). CarefulGallop=0 turns it off.

## 0.1.0 — 2026-11-17
- Autopilot to the map waypoint: on horseback, on foot, driving a wagon or coach.
- Start/stop: D-pad left (gamepad, read through XInput) or K; next speed: D-pad right or L.
- Horse and wagon on the reins: the mod moves the left stick along a navmesh path (camera-relative, through the gamepad
  and the game's control values), taps the speed button to hold walk/trot/gallop (horse 1.6/4.5/9 m/s measured 4.2–5 and
  8–9), slows down when faster than the chosen speed. The game's tasks leave a ridden horse or a driven wagon standing.
- On foot: the game's navmesh walk/run/sprint.
- Long trips in legs of 150 m; shorter legs when no path is found; stuck (less than 4 m in 6 s): back away, detours
  at 90°/150°, after 4 tries the reins go back to the player.
- Stops on arrival (waypoint cleared), when you move the stick or WASD, on danger (attack, predator within 35 m, a hit
  to Arthur or the horse), when you fall off or leave the wagon, when the waypoint is removed.
- Russian and English notices, TrailGuide.ini for every setting.
