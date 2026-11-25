# Trail Guide — features

Status: ✅ works in game (checked, date) · 🟡 built, partly checked · ⬜ built, not checked yet · 🚫 not possible / dropped

## Start and stop
- ✅ Start/stop toward the map waypoint: keyboard K (checked 17.11 with a real waypoint); gamepad D-pad down twice
  within 400 ms, one press still shows the cores (0.1.5; ⬜ the double press on his pad is still to be checked)
- ✅ Buttons count only in free play: not in the pause menu, the cooking list, the satchel, a shop, without control or
  in a scene (0.1.6; two presses down in the cooking menu started it on 19.11)
- ✅ Without a waypoint: notice «Автопилот: сначала поставь метку на карте» (code path; the text shows like the others)
- ✅ Short notices top left, 3 s, Russian/English by the game's language
- ✅ Stops when you move: WASD (checked 17.11) or the left stick past half for a quarter second (XInput, ⬜ real pad)
- ✅ The waypoint moved while riding: new course; removed: stops
- ✅ Arrival: stops 12 m (horse) / 3 m (foot) / 15 m (wagon) from the waypoint and clears it, a short pull on the reins

## Ways to travel
- ✅ On horseback: the reins (the mod moves the horse's stick along a navmesh path; game tasks leave a ridden horse
  standing — checked 17.11 for five kinds of tasks). Steering through the gamepad (XInput override, the game's
  pad mode) and through the game's control values (keyboard mode) — both checked 17.11; the horse reads the stick
  as seen from the camera
- ✅ On foot: the game's navmesh walk (checked 17.11: 40 m, 1.4 m/s)
- ✅ Driving a wagon or a coach: the same reins (CART01, 4.5–5 m/s at the middle speed, 17.11)
- ✅ Long trips: Strawberry → Dakota River 1385 m at the gallop step in 9.5 min, no falls, detours around rocks and the
  river bank (18.11); on foot 470 m at a sprint (6.8 m/s) to the end (18.11)
- ✅ Follows the game's GPS line (0.1.7): the red route to the waypoint, read point by point from the game
  (_FIND_CLOSEST_GPS_POSITION, the whole route); a new route when the game redraws it; legs where it ends short of
  the waypoint. Test rides 22.11: west of Valentine → Mount Hagen (winding forest and mountain trail, 949 m straight)
  in 4 min 11 s, Valentine → Cornwall Kerosene & Tar in 2.5 min at the gallop, both on the line the whole way, no
  detours (⬜ his ride)
- ✅ Without a GPS line (no route yet, a test target): road legs while a road near Arthur heads toward the target;
  across country otherwise
- ❌ Road pacer (0.1.5–0.1.6, an invisible AI cart ahead): removed in 0.1.7, on 22.11 the cart no longer set off
- 🟡 Smoother start at speed (0.1.6): keeps the pace it was started at, no reining a horse slightly too fast (⬜ his
  check in game)
- ✅ Careful gallop: a trot on bends, among trees and rocks and where no path is found (a gallop there threw Arthur 3
  times on 18.11 before this); the last 100 m at a trot. A fall at speed on rough ground can still happen — then the
  autopilot stops with «ты не в седле»

## Speed
- ✅ Three speeds, next one with D-pad right / L (checked: L switched trot → gallop 17.11)
- ✅ Flat out (0.1.8, his ask 24.11): a fourth step on horseback, spurs up to the horse's top speed, no trot on bends,
  gallop while the horse's stamina is low; the spur rhythm is searched per ride (his rides 25.11: every 120–170 ms,
  12.5 m/s, peaks 12.9–14.4)
- ✅ Traffic (0.1.8, v3 25.11): riders, wagons, walkers and animals are passed in a lane beside the path chosen early
  from both speeds; the pace is kept when the lane can be reached in time, slowed only as far as needed, the brake only
  before a real touch. Test window 25.11: two oncoming riders mid-road passed at 12–13 m/s, a busy stretch (two riders
  and a wagon) at 6–11 m/s, no falls after the last fixes (two falls during the tuning, both fixed)
- ✅ No waypoint: follows the job's GPS route (window 25.11: «по маршруту задания» with a test route); ⬜ a real
  prisoner delivery
- ✅ Trot 4.2–5.0 m/s, gallop 8–9 m/s (17.11); walk ⬜ measured (1.5 m/s with a plain forward stick)
- Starting speeds: horse trot, on foot walk, wagon medium (TrailGuide.ini)

## Danger
- ✅ A scared horse (bolting) ends the autopilot at once, «конь испугался — поводья у тебя» (18.11, Saint Denis road: stopped instead of a fall); NoBucking while riding
- ✅ Notices show on screen (fixed 18.11: before 0.1.2 they never appeared)
- ✅ A predator within 35 m stops it (wolf at 28 m, 17.11)
- ✅ Someone attacking you (a bandit at 24 m: «Автопилот: опасность!», 17.11)
- ⬜ You or the horse getting hurt (a hit within a second; the slow drain of an empty health core no longer counts)
- ⬜ Falling off the horse
- Threats that were already near when you started are ignored (so you can ride away from them)

## Test rounds 18.11 (4 rounds, 24 rides)
- Arrived: Valentine → Emerald gallop (3×), Strawberry → Valentine gallop, forest gallop and trot, Valentine town walk and
  run, field sprint, road wagon 1.5 km
- Known: the road west of Saint Denis (≈1755..1831, −600..−745) — horses and wagon teams get scared there (people by
  the road); the autopilot stops; a gallop can still hit something solid at 9 m/s (look-ahead now ~2 s)

## Company
- ✅ The Frontier Dog companion follows at a trot (3–17 m behind, 17.11); at a gallop it falls 80–120 m behind (Frontier
  Dog brings it back on its own)

## Camera
- ⬜ CinematicCamera=1 turns the game's cinematic camera on while it runs; the game's own cinematic button works anyway

## Not possible / not done
- The game's own cinematic autopilot cannot be started from a script with the horse standing (SET_CINEMATIC_MODE_ACTIVE,
  17.11)
