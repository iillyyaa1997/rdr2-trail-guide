#include "mod/autopilot.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "core/log.h"
#include "core/strutil.h"
#include "mod/game.h"
#include "mod/input.h"
#include "mod/lang.h"
#include "mod/gpsline.h"
#include "mod/traffic.h"
#include "sdk/natives.gen.h"

namespace tg::autopilot {

using namespace game;

// ------------------------------------------------------------------------------------------------ settings
struct Settings {
    float speed[4][4] = {};      // [mode][step]: move blend ratio (horse, foot) or m/s (wagon); step 3 only on horseback
    int step[4] = {0, 1, 1, 1};  // starting speed per mode
    float arrive[4] = {0, 12, 3, 15};
    int method[4] = {0, 0, 0, 0};
    float legLength = 0;         // > 0: travel in legs of this length (snapped to the nearest road when RoadSnap=1)
    bool roadSnap = true;
    bool stopOnDanger = true, stopOnTakeover = true, cinematic = false, clearWaypoint = true;
    float predatorRange = 35, threatRange = 60, takeover = 0.5f;
    int takeoverMs = 250, damage = 3, noticeMs = 3000, stuckMs = 9000, stuckTries = 4;
    int wagonFlags = 0;
    float gait[4] = {1.6f, 4.5f, 9.0f, 13.0f};  // reins: horse speed (m/s) held at each step; 13 = flat out (24.11: «есть ли
                                               // скорость побыстрее?» - taps the spur up to what the horse can do)
    float spentStamina = 0.25f, restedStamina = 0.6f;  // flat out: back to a gallop below this share of the horse's stamina
    float wagonGait[3] = {2.0f, 4.0f, 7.0f};
    int repathMs = 3000, tapMs = 600, brakeMs = 50;
    int flatSpurMs = 0, flatPressMs = 100;  // flat out: a press this long every flatSpurMs; 0 = search the rhythm (25.11)
    bool flatHold = false;                    // flat out: hold the button between the presses instead of letting go
    float pointReach = 5, steerDeg = 35;
    bool steerCamera = true;  // the stick as seen from the camera (window 17.11: a forward pad stick turned the horse to
                              // the camera's view and walked it there); 'horse' = relative to the horse's nose
    bool padSteer = true;      // also steer through the gamepad (XInput override), not only the game's control values
    bool carefulGallop = true; // a trot on bends and among obstacles even at the gallop step
    bool lookAhead = true;     // a ray ahead slows the horse (or the team) before something solid
    bool traffic = true;       // riders, wagons and walkers in a corridor ahead: slow down and swerve (25.11)
    float trafficTtc = 3.0f, trafficSwerve = 30.0f;  // seconds to reach them that count; degrees of the swerve
    bool noBucking = true;     // the horse may not buck Arthur off while the autopilot rides
    bool gpsLine = true;       // follow the red route while riding or driving and use it for intermediate walking legs
    bool roads = true;         // legs along the road network when a road near Arthur heads to the target
    float roadReach = 40;      // a road this close counts as near
};
static Settings S;
static int g_stepNow[4] = {0, 1, 1, 1};  // current speed per mode (a change stays until the game restarts)
// on horseback four steps (walk, trot, gallop, flat out), on foot and in a wagon three
static int stepCount(Mode m) { return m == Mode::Horse ? 4 : 3; }

static void loadSpeeds(const KvFile& ini, const char* key, Mode m, const char* def) {
    std::vector<double> v = ini.getFloats(key);
    if (v.size() != 3) {
        KvFile d;
        d.parse(std::string("x=") + def);
        v = d.getFloats("x");
    }
    for (int i = 0; i < 3; ++i) S.speed[int(m)][i] = float(v[i]);
    S.speed[int(m)][3] = S.speed[int(m)][2];  // flat out: the game's tasks know no faster ratio, only the reins spur
}

void init(const KvFile& ini) {
    loadSpeeds(ini, "HorseSpeeds", Mode::Horse, "1.0,2.0,3.0");
    {
        std::vector<double> g = ini.getFloats("HorseGaits");  // 3 values (older ini) or 4 with flat out
        if (g.size() == 3 || g.size() == 4)
            for (size_t i = 0; i < g.size(); ++i) S.gait[i] = float(g[i]);
    }
    {
        std::vector<double> g = ini.getFloats("WagonGaits");
        if (g.size() == 3)
            for (int i = 0; i < 3; ++i) S.wagonGait[i] = float(g[i]);
    }
    S.repathMs = int(ini.getInt("RepathMs", 3000));
    S.tapMs = int(ini.getInt("SpeedTapMs", 600));
    S.flatSpurMs = int(ini.getInt("FlatOutSpurMs", 0));  // 0 = find the fastest rhythm while riding
    S.flatPressMs = int(ini.getInt("FlatOutPressMs", 100));
    S.flatHold = ini.getBool("FlatOutHold", false);
    S.brakeMs = int(ini.getInt("BrakeTapMs", 50));
    S.steerDeg = float(ini.getFloat("SteerDegrees", 35));
    S.steerCamera = ini.get("SteerRelativeTo", "camera") != "horse";
    S.padSteer = ini.getBool("PadSteering", true);
    S.carefulGallop = ini.getBool("CarefulGallop", true);
    S.lookAhead = ini.getBool("LookAhead", true);
    S.traffic = ini.getBool("Traffic", true);
    S.trafficTtc = float(ini.getFloat("TrafficSeconds", 3.0));
    S.trafficSwerve = float(ini.getFloat("TrafficSwerve", 30));
    S.noBucking = ini.getBool("NoBucking", true);
    S.gpsLine = ini.getBool("GpsLine", true);
    S.roads = ini.getBool("FollowRoads", true);
    S.roadReach = float(ini.getFloat("RoadReach", 40));
    if (S.padSteer) input::padHookInstall();
    S.spentStamina = float(ini.getFloat("FlatOutStaminaLow", 0.25));
    S.restedStamina = float(ini.getFloat("FlatOutStaminaBack", 0.6));
    TG_INFO("reins: gaits %.1f/%.1f/%.1f/%.1f m/s, steer %s, pad steering %s", S.gait[0], S.gait[1], S.gait[2], S.gait[3],
            S.steerCamera ? "camera" : "horse", S.padSteer ? input::padHookInfo().c_str() : "off");
    S.pointReach = float(ini.getFloat("PointReach", 5));
    loadSpeeds(ini, "FootSpeeds", Mode::Foot, "1.0,2.0,3.0");
    loadSpeeds(ini, "WagonSpeeds", Mode::Wagon, "4,7,11");
    auto clampStep = [](long long v, long long top = 3) { return int(std::min<long long>(top, std::max<long long>(1, v))) - 1; };
    S.step[int(Mode::Horse)] = clampStep(ini.getInt("HorseSpeed", 2), 4);
    S.step[int(Mode::Foot)] = clampStep(ini.getInt("FootSpeed", 1));
    S.step[int(Mode::Wagon)] = clampStep(ini.getInt("WagonSpeed", 2));
    S.arrive[int(Mode::Horse)] = float(ini.getFloat("ArriveHorse", 12));
    S.arrive[int(Mode::Foot)] = float(ini.getFloat("ArriveFoot", 3));
    S.arrive[int(Mode::Wagon)] = float(ini.getFloat("ArriveWagon", 15));
    S.method[int(Mode::Horse)] = int(ini.getInt("HorseMethod", 5));
    S.method[int(Mode::Foot)] = int(ini.getInt("FootMethod", 0));
    S.method[int(Mode::Wagon)] = int(ini.getInt("WagonMethod", 5));
    S.legLength = float(ini.getFloat("LegLength", 150));
    S.roadSnap = ini.getBool("RoadSnap", false);
    S.stopOnDanger = ini.getBool("StopOnDanger", true);
    S.stopOnTakeover = ini.getBool("StopOnTakeover", true);
    S.cinematic = ini.getBool("CinematicCamera", false);
    S.clearWaypoint = ini.getBool("ClearWaypointOnArrival", true);
    S.predatorRange = float(ini.getFloat("PredatorRange", 35));
    S.takeover = float(ini.getFloat("TakeoverStick", 0.5));
    S.takeoverMs = int(ini.getInt("TakeoverMs", 250));
    S.damage = int(ini.getInt("DamageToStop", 3));
    S.noticeMs = int(ini.getInt("NoticeMs", 3000));
    S.stuckMs = int(ini.getInt("StuckMs", 6000));
    S.stuckTries = int(ini.getInt("StuckTries", 4));
    S.wagonFlags = int(ini.getInt("WagonDrivingFlags", 0));
    for (int i = 0; i < 4; ++i) g_stepNow[i] = S.step[i];
    TG_INFO("autopilot: horse %.2f/%.2f/%.2f method %d, foot %.2f/%.2f/%.2f, wagon %.1f/%.1f/%.1f, legs %.0f m, danger %d, "
            "predators %.0f m, takeover %d, cinematic %d",
            S.speed[1][0], S.speed[1][1], S.speed[1][2], S.method[1], S.speed[2][0], S.speed[2][1], S.speed[2][2],
            S.speed[3][0], S.speed[3][1], S.speed[3][2], S.legLength, int(S.stopOnDanger), S.predatorRange,
            int(S.stopOnTakeover), int(S.cinematic));
}

// ------------------------------------------------------------------------------------------------ state
static Mode g_mode = Mode::Off;
static bool g_override = false;
static bool g_finishingWalk = false;
static bool g_routeMode = false;  // riding a job's GPS route that has no waypoint (25.11: a prisoner to the sheriff)
static Vector3 g_target, g_leg;
static Ped g_horse = 0;
static Vehicle g_wagon = 0;
static int g_health = 0, g_horseHealth = 0, g_healthAt = 0;
static float g_best = 1e9f;
static Vector3 g_stuckPos;  // where Arthur was when he last moved 4 m
static int g_bestAt = 0, g_tries = 0;
static int g_nextCheck = 0, g_nextScan = 0, g_moveSince = 0;
static bool g_armed = false;  // the stick was let go after the start (a held stick does not stop it at once)
static std::vector<Ped> g_ignored;  // threats that were already there when the player started it
static int g_logUntil = 0, g_nextLog = 0;
static bool g_cineOn = false;

bool running() { return g_mode != Mode::Off; }
Mode mode() { return g_mode; }

static const char* modeName(Mode m) {
    switch (m) {
        case Mode::Horse: return "horse";
        case Mode::Foot: return "foot";
        case Mode::Wagon: return "wagon";
        default: return "off";
    }
}

static Mode detectMode(Ped pl, Ped& horse, Vehicle& wagon) {
    horse = 0;
    wagon = 0;
    if (PED::IS_PED_IN_ANY_VEHICLE(pl, false)) {
        Vehicle v = PED::GET_VEHICLE_PED_IS_IN(pl, false);
        if (v && VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == pl) {
            wagon = v;
            return Mode::Wagon;
        }
        return Mode::Off;  // a passenger: nothing to steer
    }
    if (PED::IS_PED_ON_MOUNT(pl)) {
        horse = PED::GET_MOUNT(pl);
        return Mode::Horse;
    }
    return Mode::Foot;
}

static std::string speedText(Mode m) {
    char id[16];
    std::snprintf(id, sizeof id, "%s.%d", modeName(m), g_stepNow[int(m)]);
    return lang::t(id);
}

static std::string kmText(float metres) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1f", metres / 1000.0f);
    std::string s = buf;
    if (lang::russian())
        for (char& c : s)
            if (c == '.') c = ',';
    return s;
}

static void notice(const std::string& text) {
    helpText(text, S.noticeMs);
    TG_INFO("notice: %s", text.c_str());
}

static bool waypoint(Vector3& out) {
    if (!MAP::IS_WAYPOINT_ACTIVE()) return false;
    out = MAP::_GET_WAYPOINT_COORDS();
    return true;
}

// z of a far point is unknown until its collision streams in: use the ground if known, else Arthur's height
static Vector3 withGround(Vector3 p, float fallbackZ) {
    float z = 0;
    if (MISC::GET_GROUND_Z_FOR_3D_COORD(p.x, p.y, 1000.0f, &z, false) && z > -100.0f) p.z = z;
    else p.z = fallbackZ;
    return p;
}

// A ground query from above can hit a roof. For a destination inside a building, look below the
// roof at the level of the nearest street without changing the waypoint's horizontal position.
static Vector3 footDestination(Vector3 top, const Vector3& from, bool retry) {
    Vector3 road;
    // Search horizontally. Arthur may still be at the bottom of a hill below the destination.
    bool nearRoad = PATH::GET_CLOSEST_VEHICLE_NODE(top.x, top.y, from.z, &road, 1, 0.0f, 0.0f)
                    && dist2d(road, top) <= 30.0f;
    float level = nearRoad ? road.z : from.z;
    if (top.z <= level + 2.5f) return top;
    float floor = 0;
    bool found = MISC::GET_GROUND_Z_FOR_3D_COORD(top.x, top.y, level + 2.5f, &floor, false)
                 && std::fabs(floor - level) <= 3.0f;
    if (!found) floor = level;
    int interior = INTERIOR::GET_INTERIOR_AT_COORDS(top.x, top.y, floor + 1.0f);
    TG_DEBUG("foot: at %.2f %.2f surface %.2f, %s %.2f, floor %.2f found %d, interior %d, retry %d",
             top.x, top.y, top.z, nearRoad ? "road" : "player", level, floor, int(found), interior, int(retry));
    if (interior || (retry && nearRoad && found)) {
        TG_INFO("foot: destination %.1f %.1f height %.2f -> %.2f (interior %d)", top.x, top.y, top.z, floor, interior);
        top.z = floor;
    }
    return top;
}

// The next point to head for: the target itself, or (LegLength > 0) a point LegLength along the way, moved onto the
// nearest road the game's GPS knows when that road is close to the line.
static float g_legScale = 1.0f;  // shrinks after paths that are not found (a leg end across a river, 17.11)
static int g_detourUntil = 0;
static float g_legStart = 0;     // the leg's length when it was set
static bool g_roadLeg = false;   // the current leg runs along a road
static bool g_walkTurn = false;  // finish walking to the corner before turning

static bool inWater(const Vector3& p) {
    float w = 0;
    return WATER::GET_WATER_HEIGHT_NO_WAVES(p.x, p.y, p.z, &w) && w > p.z + 0.3f;
}

// Along the roads: from the road node nearest Arthur, step from node to node, each time the node that heads toward the
// target (the game's road graph for wagons). Stops when the road turns away from
// the target; false when there is no road near or it does not lead our way for at least 40 m.
static bool roadLeg(const Vector3& from, float len, Vector3& out) {
    Vector3 cur;
    if (!PATH::GET_CLOSEST_VEHICLE_NODE(from.x, from.y, from.z, &cur, 1, 3.0f, 0.0f) || dist2d(cur, from) > S.roadReach)
        return false;
    float walked = 0;
    for (int k = 0; k < 24 && walked < len; ++k) {
        float d = dist2d(cur, g_target);
        if (d < 1.0f) break;
        Vector3 probe(cur.x + (g_target.x - cur.x) / d * 15.0f, cur.y + (g_target.y - cur.y) / d * 15.0f, cur.z);
        Vector3 n;
        float h = 0;
        if (!PATH::GET_NTH_CLOSEST_VEHICLE_NODE_FAVOUR_DIRECTION(probe.x, probe.y, probe.z, g_target.x, g_target.y, g_target.z, 1,
                                                                 &n, &h, 1, 0, 0))
            break;
        float step = dist2d(n, cur);
        if (step < 3.0f || dist2d(n, g_target) > d + 2.0f) break;  // no progress along the road toward the target
        walked += step;
        cur = n;
    }
    if (walked < 40.0f) return false;
    out = cur;
    return true;
}

static Vector3 nextLeg(const Vector3& from) {
    float d = dist2d(from, g_target);
    float len = S.legLength * g_legScale;
    bool direct = S.legLength <= 0 || d <= len * 1.3f;
    g_walkTurn = false;
    Vector3 road;
    bool turn;
    // On a short walk only use a corner that brings Arthur closer and is itself nearer than the waypoint.
    if (g_mode == Mode::Foot && S.roads && S.gpsLine && !g_override && len > 0 && d > 30.0f &&
        gpsline::walkingLeg(from, g_target, len, road, turn) &&
        (!direct || (turn && dist2d(from, road) < d && dist2d(road, g_target) < d))) {
        g_walkTurn = turn;
        TG_DEBUG("walking GPS %s %.1f %.1f (%.0f m from Arthur)", turn ? "turn" : "leg", road.x, road.y, dist2d(road, from));
        return road;
    }
    if (direct) {
        Vector3 goal = withGround(g_target, from.z);
        return g_mode == Mode::Foot ? footDestination(goal, from, false) : goal;
    }
    g_roadLeg = false;
    if (S.roads && roadLeg(from, len, road)) {
        TG_DEBUG("road leg %.1f %.1f (%.0f m from Arthur)", road.x, road.y, dist2d(road, from));
        g_roadLeg = true;
        return road;
    }
    float k = len / d;
    Vector3 p(from.x + (g_target.x - from.x) * k, from.y + (g_target.y - from.y) * k, from.z);
    if (S.roadSnap) {
        Vector3 road;
        if (MAP::_FIND_CLOSEST_GPS_POSITION(p.x, p.y, p.z, &road) && dist2d(road, p) < len * 0.5f) p = road;
    }
    p = withGround(p, from.z);
    // A straight leg can land on a roof too. Search for a safe point at the floor level first.
    if (g_mode == Mode::Foot) p = footDestination(p, from, false);
    // the end on ground a ped can stand on, out of the water
    Vector3 safe;
    if (PATH::GET_SAFE_COORD_FOR_PED(p.x, p.y, p.z, true, &safe, 0) && dist2d(safe, p) < len * 0.4f && !inWater(safe)) p = safe;
    return p;
}

// ------------------------------------------------------------------------------------------------ reins (horse)
// A task given to the mounted player does not move a player's horse (window 17.11: status 'performing' at 0 m/s, with
// and without player control, on Arthur and on the horse); the stick does (a simulated stick walked it at 1.5 m/s).
// So the reins push the horse's stick every frame along a navmesh path and tap the speed button to hold the gait.
static Hash kHorseLR = 0, kHorseUD = 0, kHorseSprint = 0, kHorseStop = 0;
struct Reins {
    int request = 0, requestAt = 0, nextRequest = 0, fails = 0;
    std::vector<Vector3> pts;
    size_t idx = 0;
    int tapUntil = 0, nextTap = 0, brakeUntil = 0, nextBrake = 0, backUntil = 0, coastUntil = 0, letGoUntil = 0;
    float topV = 0;  // flat out: the best speed this ride (log)
    // flat out rhythm search (25.11 «попробуй достигнуть максимальной скорости»): near top speed each candidate spur
    // period runs for a slot, its mean speed is kept, the fastest wins for the rest of the ride
    int tuneIdx = 0, tuneSlotAt = 0, tuneN = 0, bestPeriod = 0;
    float tuneSum = 0, tuneMean[5] = {0, 0, 0, 0, 0};
    bool tuned = false;
    float prevV = 0;
    int prevVAt = 0;
    int nextProbe = 0, blockedUntil = 0, blockedCap = 1;
    int nextTraffic = 0, trafficUntil = 0, trafficCap = 3, trafficLogged = 0;  // oncoming riders, wagons, walkers (25.11)
    int trafficBrakeUntil = 0, crowdUntil = 0, trafficSeenAt = 0, trafficSteerAt = 0, trafficCappedAt = 0;
    int trafficLoggedCap = 3;
    bool trafficLoggedBrake = false;
    float lane = 0, laneTarget = 0, laneAhead = 8.0f;  // metres right of the path the horse keeps to pass someone
    int laneAt = 0, laneSeenAt = 0;
    float want = 0, cam = 0;
    bool winded = false;  // flat out paused: the horse's stamina ran low, a gallop until it is back up
    bool flatLogged = false;
};
static Reins R;
static traffic::PathFrame g_trafficFrame;  // the path ahead, rebuilt by the traffic check every 0.1 s
static int g_postBrakeUntil = 0;  // a short pull on the reins after arriving
static int g_nextLineTry = 0;     // no GPS line yet (a route still being drawn): look again every 5 s while riding

static float headingTo(const Vector3& from, const Vector3& to) {
    return std::atan2(-(to.x - from.x), to.y - from.y) * 57.2957795f;  // the game's heading: 0 north, 90 west
}
static float wrap180(float a) {
    while (a > 180) a -= 360;
    while (a < -180) a += 360;
    return a;
}

static void reinsReset() {
    R = Reins{};
    if (!kHorseLR) {
        kHorseLR = MISC::GET_HASH_KEY("INPUT_HORSE_MOVE_LR");
        kHorseUD = MISC::GET_HASH_KEY("INPUT_HORSE_MOVE_UD");
        kHorseSprint = MISC::GET_HASH_KEY("INPUT_HORSE_SPRINT");
        kHorseStop = MISC::GET_HASH_KEY("INPUT_HORSE_STOP");
    }
}

static void reinsPath(Entity horse, const Vector3& from) {
    int t = now();
    if (R.request) {
        if (PATH::_NAVMESH_REQUESTED_PATH_WAYPOINTS_FOUND(R.request)) {
            int n = PATH::_NAVMESH_REQUESTED_PATH_NUM_WAYPOINTS(R.request);
            if (n > 0) {
                R.pts.clear();
                for (int i = 0; i < n; ++i) R.pts.push_back(PATH::_NAVMESH_REQUESTED_PATH_WAYPOINT_BY_INDEX(R.request, i));
                R.idx = n > 1 ? 1 : 0;
            }
            TG_DEBUG("path %d: %d points in %d ms", R.request, n, t - R.requestAt);
            R.request = 0;
            R.fails = 0;
        } else if (t - R.requestAt > 3000 || (t - R.requestAt > 500 && PATH::_NAVMESH_REQUESTED_PATH_QUERY_STATUS(R.request) == 1)) {
            // no path to this leg end: straight on for now, and a shorter leg next time
            TG_DEBUG("path %d not found (status %d, %d ms): straight to the leg", R.request,
                     PATH::_NAVMESH_REQUESTED_PATH_QUERY_STATUS(R.request), t - R.requestAt);
            R.pts = {g_leg};
            R.idx = 0;
            R.request = 0;
            if (++R.fails >= 4 && g_legScale > 0.3f) {  // 2 misses for the horse, 2 for Arthur: a shorter leg
                g_legScale *= 0.5f;
                R.fails = 0;
                g_leg = nextLeg(from);
                g_legStart = dist2d(from, g_leg);
                TG_DEBUG("leg shortened to %.0f m: %.1f %.1f", S.legLength * g_legScale, g_leg.x, g_leg.y);
            }
        }
        return;
    }
    if (t >= R.nextRequest) {
        // the path for the horse's own body first (a man's path squeezes between trees where a galloping horse throws
        // Arthur, 18.11); after two misses one for Arthur on foot
        Entity who = (R.fails < 2 && ENTITY::IS_ENTITY_A_PED(horse)) ? horse : PLAYER::PLAYER_PED_ID();
        int id = PATH::NAVMESH_REQUEST_PATH(who, from.x, from.y, from.z, g_leg.x, g_leg.y, g_leg.z, 0);
        if (id <= 0) {  // the game's request slots are busy: try again shortly
            R.nextRequest = t + 1000;
        } else {
            R.request = id;
            R.requestAt = t;
            R.nextRequest = t + S.repathMs;
        }
        if (R.pts.empty()) R.pts = {g_leg};  // head for the leg until the path comes
    }
}

static void reinsDrive(Entity horse, Mode mode) {
    Vector3 hp = pos(horse);
    // on the GPS line (a road): straight at the next line point; off it (the start in a town, 18.11 Strawberry: the horse
    // stood against a fence 18 m from the road) or after a miss, a navmesh path to that point
    if (gpsline::active() && gpsline::onLine(hp) && dist2d(hp, g_leg) < 25.0f && g_tries == 0 && now() >= g_detourUntil) {
        R.pts = {g_leg};
        R.idx = 0;
    } else {
        reinsPath(horse, hp);
    }
    while (R.idx + 1 < R.pts.size() && dist2d(hp, R.pts[R.idx]) < S.pointReach) ++R.idx;
    Vector3 aim = R.pts.empty() ? g_leg : R.pts[R.idx];
    R.want = headingTo(hp, aim);
    float pathHeading = R.want;
    // traffic v3 (25.11 «слишком сильно тормозит на максимальной скорости, можно умнее»; traffic.h): every 0.1 s where
    // each rider, wagon and walker will be when we meet it, from both velocities; a swerve that passes it with room
    // keeps the pace, a slower gait only when a swerve needs one, the brake only when no pace leaves room. v2 dropped
    // to a trot or a walk with RB for anyone in a wide corridor (a man 2.5 m off the road cost the flat out)
    {
        int tn = now();
        if (S.traffic && tn >= R.nextTraffic) {
            R.nextTraffic = tn + 100;
            float vMe = ENTITY::GET_ENTITY_SPEED(horse);
            float ph = pathHeading * 0.0174533f;  // the plan's frame: the path's heading, not the swerving horse's
            float fx = -std::sin(ph), fy = std::cos(ph);  // forward (no path: the frame runs straight on)
            float reach = 15.0f + vMe * 4.5f;
            // the path ahead as the frame: road users are placed along it, so one round a bend is still on our line
            // From the path point behind us, so our own place is measured on it too: everything is placed relative to
            // our line, parallel to the path (25.11 window: mid-swerve, 1 m off the path, a man 1 m off it on the same
            // side read as clear of us - Arthur was thrown)
            traffic::PathFrame& frame = g_trafficFrame;
            // on the GPS line the reins hold only the next point: the frame takes the walked line ahead (~200 m)
            static std::vector<Vector3> line;
            static Vector3 lineBehind;
            static bool haveBehind = false;
            const std::vector<Vector3>* src = &R.pts;
            size_t first = R.idx;
            Vector3 start = hp;
            if (gpsline::active() && R.pts.size() <= 1) {
                gpsline::pointsAhead(line);
                if (!line.empty()) {
                    if (haveBehind && dist2d(lineBehind, line.front()) > 0.5f && dist2d(lineBehind, line.front()) < 30.0f) start = lineBehind;
                    src = &line;
                    first = 0;
                }
            } else if (R.idx > 0 && R.idx <= R.pts.size()) {
                start = R.pts[R.idx - 1];
            }
            // the line point we last headed for becomes the one behind us once reached: our own offset is measured on it
            if (src == &line && !line.empty()) {
                static Vector3 lastFront;
                if (dist2d(lastFront, line.front()) > 0.5f) {
                    if (lastFront.x != 0.0f || lastFront.y != 0.0f) { lineBehind = lastFront; haveBehind = true; }
                    lastFront = line.front();
                }
            }
            frame.xs.assign(1, start.x);
            frame.ys.assign(1, start.y);
            float run = 0;
            for (size_t i = first; i < src->size() && run < reach + 10.0f; ++i) {
                const Vector3& q = (*src)[i];
                float lx = frame.xs.back(), ly = frame.ys.back();
                float seg = std::hypot(q.x - lx, q.y - ly);
                if (seg < 0.5f) continue;
                run += seg;
                frame.xs.push_back(q.x);
                frame.ys.push_back(q.y);
            }
            if (frame.xs.size() < 2) {  // no path: straight on along the heading
                frame.xs.push_back(hp.x + fx * (reach + 10.0f));
                frame.ys.push_back(hp.y + fy * (reach + 10.0f));
            }
            frame.build();
            float s0 = 0, e0 = 0, t0x, t0y;  // where we are on it: metres along, metres right of the path
            if (!frame.project(hp.x, hp.y, s0, e0, t0x, t0y)) s0 = e0 = 0;
            static std::vector<traffic::Other> others;
            others.clear();
            Ped pl = player();
            int group = PED::GET_PED_GROUP_INDEX(pl);
            auto add = [&](Entity e, traffic::Body b) {
                Vector3 q = pos(e);
                float dx = q.x - hp.x, dy = q.y - hp.y, flatD = std::sqrt(dx * dx + dy * dy);
                if (flatD > reach + 25.0f) return;
                // another level (a bridge, a ledge) - but a road climbs: 4 m plus a fifth of the distance (25.11: a man
                // up the road was skipped until 16 m out, the old flat 4 m)
                if (std::fabs(q.z - hp.z) > 4.0f + 0.2f * flatD) return;
                float x, y, tx, ty;
                if (!frame.project(q.x, q.y, x, y, tx, ty)) return;
                x -= s0;  // metres ahead of us along the path; y stays metres off the path (the plan's lanes)
                if (x < -3.0f || x > reach || std::fabs(y) > 25.0f) return;
                float nx = ty, ny = -tx;  // the path's right there
                Vector3 ve = ENTITY::GET_ENTITY_VELOCITY(e, 0);
                Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
                traffic::Other o;
                o.id = e;
                o.x = x;
                o.y = y;
                o.vx = ve.x * tx + ve.y * ty;
                o.vy = ve.x * nx + ve.y * ny;
                o.hx = fw.x * tx + fw.y * ty;
                o.hy = fw.x * nx + fw.y * ny;
                float hn = std::sqrt(o.hx * o.hx + o.hy * o.hy);
                if (hn > 0.1f) { o.hx /= hn; o.hy /= hn; } else { o.hx = 1; o.hy = 0; }
                o.body = b;
                others.push_back(o);
            };
            static int peds[512];
            int n = worldGetAllPeds(peds, 512);
            for (int i = 0; i < n; ++i) {
                Ped q = peds[i];
                if (q == pl || q == horse || !ENTITY::DOES_ENTITY_EXIST(q)) continue;
                if (PED::IS_PED_GROUP_MEMBER(q, group, false)) continue;  // Arthur's own dog and gang at his side
                if (PED::GET_MOUNT(q) || PED::IS_PED_IN_ANY_VEHICLE(q, false)) continue;  // the mount or the wagon counts
                bool horseLike = PED::_IS_THIS_MODEL_A_HORSE(ENTITY::GET_ENTITY_MODEL(q));
                add(q, horseLike ? traffic::Body{1.2f, 0.45f} : traffic::Body{0.35f, 0.35f});
                if (!others.empty() && others.back().id == q) {
                    others.back().wander = horseLike ? 0.15f : ENTITY::GET_IS_ANIMAL(q) ? 0.4f : 0.25f;
                    // a wagon's team is part of the wagon: not three road users (25.11 window: a wagon read as a crowd
                    // and held the flat out to a gallop)
                    if (horseLike && PED::_GET_VEHICLE_DRAFT_HORSE_IS_ATTACHED_TO(q)) others.back().crowd = false;
                }
            }
            static int veh[128];
            int nv = worldGetAllVehicles(veh, 128);
            for (int i = 0; i < nv; ++i) {
                if (veh[i] == g_wagon || !ENTITY::DOES_ENTITY_EXIST(veh[i])) continue;
                Vector3 lo, hi;
                MISC::GET_MODEL_DIMENSIONS(ENTITY::GET_ENTITY_MODEL(veh[i]), &lo, &hi);
                traffic::Body b{std::max(1.0f, (hi.y - lo.y) * 0.5f), std::max(0.6f, (hi.x - lo.x) * 0.5f)};
                if (b.halfLen > 8.0f || b.halfWid > 3.0f) b = traffic::Body{3.0f, 1.3f};  // a train car or a bad read
                add(veh[i], b);
                if (!others.empty() && others.back().id == veh[i]) others.back().wander = 0.1f;
            }
            traffic::Params P;
            P.horizon = S.trafficTtc + vMe * 0.08f;  // 3 s, ~4 s flat out
            P.maxSteerDeg = S.trafficSwerve;
            traffic::Body me = mode == Mode::Wagon ? traffic::Body{3.0f, 1.3f} : traffic::Body{1.3f, 0.5f};
            int gaitNow = mode == Mode::Wagon ? 2 : g_stepNow[int(mode)];
            int prefer = R.laneTarget > 0.3f ? 1 : R.laneTarget < -0.3f ? -1 : 0;  // the side being taken
            traffic::Decision d = traffic::decide(others, vMe, gaitNow, S.gait, me, P, prefer, e0, R.laneTarget);
            if (vMe < 2.0f) d = traffic::Decision{};  // barely moving: the others walk round us (a dog at a standstill read as a threat)
            if (d.plan.crowd >= 3 && tn >= R.crowdUntil) TG_INFO("traffic: %d near our line ahead - a gallop at most for now", d.plan.crowd);
            if (d.plan.crowd >= 3) R.crowdUntil = tn + 4000;
            if (d.plan.any) {
                R.trafficSeenAt = tn;
                // a lane beside the path: the shift from where we are now, held until it is passed; the aim point
                // that close ahead that the swerve's angle comes out as the plan's (25.11 window: a swerve added to the
                // heading was undone by the aim point pulling back onto the path - two riders met us 0.4 m off)
                float want = d.plan.lane;
                if (std::fabs(want - R.laneTarget) > 0.2f || R.laneSeenAt == 0) R.laneTarget = want;
                float tanA = std::tan(std::max(1.0f, std::fabs(d.plan.steerDeg)) * 0.0174533f);
                R.laneAhead = std::max(4.0f, std::min(std::max(6.0f, vMe * 0.8f), std::fabs(d.plan.shift) / tanA));
                R.laneSeenAt = tn;
                if (d.cap < 3) {
                    if (tn >= R.trafficUntil) R.trafficCappedAt = tn;
                    R.trafficCap = d.cap;
                    R.trafficUntil = tn + 300;
                }
                if (d.brake) R.trafficBrakeUntil = tn + 200;
                if (d.brake && d.plan.t < 1.0f) R.coastUntil = tn + 250;
                if (R.trafficLogged != d.plan.id || R.trafficLoggedCap != d.cap || R.trafficLoggedBrake != d.brake) {
                    R.trafficLogged = d.plan.id;
                    R.trafficLoggedCap = d.cap;
                    R.trafficLoggedBrake = d.brake;
                    float ox = 0, oy = 0;
                    for (const traffic::Other& o : others)
                        if (o.id == d.plan.id) { ox = o.x; oy = o.y; }
                    static const char* kPace[4] = {"walk", "trot", "gallop", "keep pace"};
                    // metres right of the path: it, us, and the lane we keep
                    TG_INFO("traffic: entity %d model 0x%08X %.0f m ahead at %+.1f m (we %+.1f), meet in %.1f s at %.1f m/s -> %s%s, lane %+.1f, swerve %.0f deg",
                            d.plan.id, ENTITY::GET_ENTITY_MODEL(d.plan.id), ox, oy, e0, d.plan.t, vMe, kPace[d.cap],
                            d.brake ? " + brake" : "", d.plan.lane, d.plan.steerDeg);
                }
            } else if (tn - R.trafficSeenAt > 400) {
                R.laneTarget = 0;  // passed: back onto the path
                R.laneSeenAt = 0;
                R.laneAhead = std::max(6.0f, vMe * 0.8f);
                if (R.trafficLogged) {
                    if (R.trafficLoggedCap < 3) TG_INFO("traffic: passed - pace back after %.1f s", (tn - R.trafficCappedAt) / 1000.0f);
                    R.trafficLogged = 0;
                    R.trafficLoggedCap = 3;
                    R.trafficLoggedBrake = false;
                }
            }
        }
        // the lane eases in and out (8 m/s sideways at most) and the horse heads for the path point laneAhead metres on,
        // moved over by the lane
        float dt = R.laneAt ? std::min(0.1f, (tn - R.laneAt) / 1000.0f) : 0.0f;
        R.laneAt = tn;
        float step = 8.0f * dt, diff = R.laneTarget - R.lane;
        R.lane += std::max(-step, std::min(step, diff));
        if (std::fabs(R.lane) > 0.05f || R.laneSeenAt) {
            float ls, le, ltx, lty, ax, ay, atx, aty;
            if (g_trafficFrame.project(hp.x, hp.y, ls, le, ltx, lty) && g_trafficFrame.pointAt(ls + R.laneAhead, ax, ay, atx, aty))
                R.want = headingTo(hp, Vector3(ax + aty * R.lane, ay - atx * R.lane, hp.z));
        }
    }
    R.cam = CAMERA::GET_GAMEPLAY_CAM_ROT(2).z;
    // The stick steers as seen from the camera, like on foot (window 17.11, pad override: stick forward turned the horse
    // toward the camera's view and walked it there at 1.55 m/s); SteerRelativeTo=horse for the other reading.
    float err = wrap180(R.want - (S.steerCamera ? R.cam : ENTITY::GET_ENTITY_HEADING(horse)));  // > 0: to the left
    float lr = std::max(-1.0f, std::min(1.0f, -err / S.steerDeg));
    float ud = std::fabs(err) > 100.0f ? -0.4f : -1.0f;  // a sharp turn: ease forward while turning
    if (S.steerCamera) {
        float r = err * 0.0174533f;
        lr = -std::sin(r);
        ud = -std::cos(r);
    }
    PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorseLR, lr);
    PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorseUD, ud);
    int t = now();
    if (t < R.backUntil) {  // stuck: back away a little before the detour
        lr = 0;
        ud = 1.0f;
    }
    int step = g_stepNow[int(mode)];
    // look ahead: a ray in front of the horse (or the team) as far as ~1.2 s of travel; something solid there (a tree,
    // a fence, a rock, a wagon, a man) and the gallop drops to a trot early (18.11: Arthur thrown at 8-9 m/s on a
    // straight with no warning)
    float vNow = ENTITY::GET_ENTITY_SPEED(horse);
    if (S.lookAhead && vNow > 3.0f && t >= R.nextProbe) {
        R.nextProbe = t + 100;
        // along the path, not the horse's nose (25.11 v3: mid-swerve or on a bend the nose points at the roadside trees)
        float hr = pathHeading * 0.0174533f;
        float fx = -std::sin(hr), fy = std::cos(hr);
        // ~2 s of travel at speed: at 8.9 m/s a hit 15 m ahead came too late for a trot (18.11)
        float start = mode == Mode::Wagon ? 3.5f : 1.8f, len = 3.0f + vNow * (vNow > 6.0f ? 2.0f : 1.2f);
        // only as far as the path runs straight: past a bend the ray met trees the path goes around
        if (!R.pts.empty() && R.idx < R.pts.size()) {
            float run = dist2d(hp, R.pts[R.idx]);
            for (size_t i = R.idx + 1; i < R.pts.size() && run < len; ++i) {
                float sh = headingTo(R.pts[i - 1], R.pts[i]);
                if (std::fabs(wrap180(sh - pathHeading)) > 12.0f) break;
                run += dist2d(R.pts[i - 1], R.pts[i]);
            }
            len = std::max(std::min(len, run + 4.0f), 6.0f + vNow * 0.6f);
        }
        // people, horses and wagons are the traffic planner's (it swerves round them); the ray keeps to trees, rocks,
        // fences and buildings
        int flags = S.traffic ? (1 | 16) : (1 | 2 | 4 | 16);
        // at the horse's chest, not 0.3 m: the low ray met the ground on every rise and the horse was reined in as if at
        // a wall (19.11 «как будто врезается куда-то»)
        Vector3 a(hp.x + fx * start, hp.y + fy * start, hp.z + 1.0f);
        Vector3 b(hp.x + fx * (start + len), hp.y + fy * (start + len), hp.z + 1.0f);
        int sh = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(a.x, a.y, a.z, b.x, b.y, b.z, flags, horse, 7);
        BOOL hit = false;
        Vector3 end, normal;
        Entity what = 0;
        SHAPETEST::GET_SHAPE_TEST_RESULT(sh, &hit, &end, &normal, &what);
        if (hit && normal.z > 0.55f) hit = false;  // ground that faces up is a slope to ride, not an obstacle
        if (hit) {
            // 25.11 v3: by how soon we get there - more than 1.6 s off a gallop is enough for now, nearer a trot
            float d = dist(hp, end);
            int cap = d > vNow * 1.6f ? 2 : 1;
            if (t >= R.blockedUntil || cap < R.blockedCap)
                TG_INFO("look-ahead: something %.0f m ahead at %.1f m/s (entity %d, model 0x%08X) -> %s", d, vNow, what,
                        what ? ENTITY::GET_ENTITY_MODEL(what) : 0, cap == 2 ? "gallop" : "trot");
            if (t >= R.blockedUntil || cap < R.blockedCap) R.blockedCap = cap;
            R.blockedUntil = t + (R.blockedCap == 2 ? 800 : 1500);
            // only something about a second away is worth letting the stick go; further off the gait just drops
            if (vNow > 6.0f && d < vNow * 1.1f && t >= R.coastUntil) R.coastUntil = t + 300;
        }
    }
    bool blockedAhead = t < R.blockedUntil;
    if (t < R.trafficUntil && step > R.trafficCap && mode != Mode::Wagon) step = R.trafficCap;
    if (t < R.crowdUntil && step > 2 && mode != Mode::Wagon) step = 2;
    if (t < R.trafficUntil && mode == Mode::Wagon) step = 0;
    // a wagon off the road goes slowly: across a bank on a bend one tipped and threw Arthur out (18.11)
    if (mode == Mode::Wagon && !g_roadLeg && !gpsline::active()) step = 0;
    if (blockedAhead && mode == Mode::Wagon) step = 0;
    if (blockedAhead && mode != Mode::Wagon && step > R.blockedCap) step = R.blockedCap;
    // careful gallop: on a bend or where the path points come thick (woods, rocks) the horse goes at a trot — a gallop
    // there threw Arthur against a tree (18.11, the path is cut for a man, narrower than a horse)
    if (step >= 2 && mode != Mode::Wagon) {
        bool blind = !gpsline::active() && R.pts.size() <= 1;  // no path found: straight at the leg end, terrain unknown (threw Arthur, 18.11)
        bool last = dist2d(hp, g_target) < 100.0f;  // the last 100 m at a trot: the waypoint can sit on a ledge (18.11)
        if (step == 2 && S.carefulGallop) {
            float bend = std::fabs(err);
            int thick = 0;
            for (size_t i = R.idx; i < R.pts.size() && i < R.idx + 4; ++i)
                if (dist2d(hp, R.pts[i]) < 30.0f) ++thick;
            if (bend > 20.0f || thick >= 3 || blind || last) step = 1;
        } else if (step == 3) {
            // flat out (his choice 24.11): no trot on bends or among trees - only the look-ahead above slows it for
            // something solid straight ahead; still a trot with no path and on the last 100 m
            if (blind || last) step = 1;
            // a spurred horse burns its stamina: below a quarter a gallop until it is back over 60 % (an empty horse
            // slows hard and can throw Arthur)
            float sn = PED::_GET_PED_STAMINA_NORMALIZED(horse);
            if (!R.flatLogged) {
                R.flatLogged = true;
                TG_INFO("flat out: target %.1f m/s, the horse's stamina %.2f (normalized)", S.gait[3], sn);
            }
            if (sn >= 0.0f) {
                if (!R.winded && sn < S.spentStamina) {
                    R.winded = true;
                    TG_INFO("flat out: the horse's stamina %.0f %% - a gallop until it recovers", sn * 100.0f);
                } else if (R.winded && sn > S.restedStamina) {
                    R.winded = false;
                    TG_INFO("flat out: stamina back at %.0f %%", sn * 100.0f);
                }
            }
            if (R.winded && step == 3) step = 2;
        }
    }
    float v = ENTITY::GET_ENTITY_SPEED(horse), vt = mode == Mode::Wagon ? S.wagonGait[step] : S.gait[step];
    // speed: a tap on the speed button only once the horse moves and faces the way (taps at a standstill piled up
    // into a gallop at the start, 17.11), a short pull when it runs faster than the chosen gait
    // speed trend over ~0.4 s: a tap only once the last one has stopped adding speed (taps at a slow start piled up:
    // a wagon at «medium» reached 7.3 m/s and threw Arthur, 18.11)
    if (t - R.prevVAt >= 400) {
        R.prevV = v;
        R.prevVAt = t;
    }
    bool rising = v > R.prevV + 0.15f;
    int tapGap = mode == Mode::Wagon ? S.tapMs * 3 : S.tapMs + 300;
    // flat out (24.11 «во весь опор - не максимальная скорость»: one tap every 0.9 s, only once the speed stopped
    // rising, topped out at 10 m/s). Players' accounts (Steam 24.11): on a pad the horse needs the button tapped again
    // and again, a tap on every gallop stride is the fastest (every second stride holds a pace, every third saves
    // stamina); holding it on a pad does not keep the sprint (a Nexus mod exists for that) - on the keyboard holding
    // Shift does. So: a press every flatSpurMs (~ a stride), whatever the speed trend, while below the top gait;
    // FlatOutHold=1 holds between the presses instead (to compare in game)
    bool flat = mode != Mode::Wagon && step == 3 && t >= R.backUntil && v > 0.8f && std::fabs(err) < 45.0f;
    bool spur = false;
    if (flat) {
        // 25.11 «я жму очень быстро»: mashing rates too, down to ~8 presses a second
        static const int kPeriods[5] = {120, 170, 240, 330, 450};
        int period = S.flatSpurMs;
        if (S.flatSpurMs <= 0) {  // auto: search the rhythm near top speed, then keep the fastest
            if (R.tuned) {
                period = R.bestPeriod;
            } else {
                period = kPeriods[R.tuneIdx];
                if (v < 8.5f || t < R.trafficUntil || t < R.blockedUntil) {
                    R.tuneSlotAt = 0;  // not at full tilt (a start, a bend, traffic): this slot starts over
                } else {
                    if (!R.tuneSlotAt) { R.tuneSlotAt = t; R.tuneSum = 0; R.tuneN = 0; }
                    if (t - R.tuneSlotAt > 1500) { R.tuneSum += v; ++R.tuneN; }  // the first 1.5 s settle into the rhythm
                    if (t - R.tuneSlotAt > 4000 && R.tuneN > 0) {
                        R.tuneMean[R.tuneIdx] = R.tuneSum / R.tuneN;
                        TG_INFO("flat out rhythm: a press every %d ms -> %.2f m/s", kPeriods[R.tuneIdx], R.tuneMean[R.tuneIdx]);
                        R.tuneSlotAt = 0;
                        if (++R.tuneIdx >= 5) {
                            int b = 0;
                            for (int i = 1; i < 5; ++i)
                                if (R.tuneMean[i] > R.tuneMean[b]) b = i;
                            R.bestPeriod = kPeriods[b];
                            R.tuned = true;
                            TG_INFO("flat out rhythm: the fastest is every %d ms (%.2f m/s) - kept for this ride", R.bestPeriod, R.tuneMean[b]);
                        }
                    }
                }
            }
        }
        if (v < vt * 0.95f && t >= R.nextTap) {
            // a fast rhythm needs a short press: half the period at most, so the button is up between presses
            int press = std::min(S.flatPressMs, std::max(50, period / 2));
            R.letGoUntil = t + (S.flatHold ? 80 : press);  // tap: pressed until then; hold: let go until then
            R.nextTap = t + period;
        }
        spur = S.flatHold ? t >= R.letGoUntil : t < R.letGoUntil;
        if (v > R.topV + 0.5f) {
            R.topV = v;
            TG_INFO("flat out: %.1f m/s", v);
        }
    } else if (t < R.tapUntil) {
        spur = true;
    } else if (step > 0 && t >= R.backUntil && v > 0.8f && v < vt * 0.85f && !rising && std::fabs(err) < 45.0f &&
               t >= R.nextTap) {
        R.tapUntil = t + 80;
        R.nextTap = t + tapGap;
    }
    if (spur && t >= R.trafficBrakeUntil) PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorseSprint, 1.0f);
    // too fast: the stop control for the keyboard, and for the pad (no brake button known) the stick let go for a
    // moment — the horse or the team eases off by itself
    bool trafficBrake = t < R.trafficBrakeUntil;
    if (trafficBrake) spur = false;
    if (t < R.brakeUntil || trafficBrake) {
        PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorseStop, 1.0f);
    } else if (mode == Mode::Wagon ? v > vt * 1.25f + 0.5f : v > vt * 1.6f + 0.5f) {
        // a horse a little too fast just gets no more taps and eases off by itself: letting the stick go every 0.8 s
        // jerked it to a near stop like a collision (19.11); only a wagon (it tips) is reined in
        if (t >= R.nextBrake) {
            R.brakeUntil = t + S.brakeMs;
            if (mode == Mode::Wagon) R.coastUntil = t + 400;
            R.nextBrake = t + 800;
        }
    }
    if (t < R.coastUntil) {
        ud = 0;
        lr *= 0.5f;
    }
    // the same through the gamepad: left stick (XInput Y up = forward), A = the horse's speed button
    if (S.padSteer) input::padOverride(lr, -ud, (spur ? 0x1000 : 0) | (trafficBrake ? 0x0200 : 0));  // A spur, RB brake
}

static void issue() {
    Ped pl = player();
    int m = int(g_mode);
    float sp = S.speed[m][g_stepNow[m]];
    const Vector3& t = g_leg;
    switch (g_mode) {
        case Mode::Horse:
            switch (S.method[m]) {
                case 1: TASK::TASK_FOLLOW_NAV_MESH_TO_COORD(g_horse, t.x, t.y, t.z, sp, -1, S.arrive[m] * 0.5f, 0, 40000.0f); break;
                case 2: TASK::TASK_MOVE_FOLLOW_ROAD_USING_NAVMESH(pl, sp, t.x, t.y, t.z, 0); break;
                case 3: TASK::TASK_FOLLOW_NAV_MESH_TO_COORD(pl, t.x, t.y, t.z, sp, -1, S.arrive[m] * 0.5f, 0, 40000.0f); break;
                case 4: TASK::TASK_GO_TO_COORD_ANY_MEANS(g_horse, t.x, t.y, t.z, sp, 0, false, 0, -1.0f); break;
                case 5: reinsReset(); break;  // reinsDrive() steers every frame
                default: TASK::TASK_GO_TO_COORD_ANY_MEANS(pl, t.x, t.y, t.z, sp, 0, false, 0, -1.0f); break;
            }
            break;
        case Mode::Foot:
            // A task queued and cleared on the same frame can still start after the arrival notice.
            if (dist2d(pos(pl), g_target) <= S.arrive[m]) return;
            if (S.method[m] == 1) TASK::TASK_GO_TO_COORD_ANY_MEANS(pl, t.x, t.y, t.z, sp, 0, false, 0, -1.0f);
            else TASK::TASK_FOLLOW_NAV_MESH_TO_COORD(pl, t.x, t.y, t.z, sp, -1, S.arrive[m] * 0.5f, 0, 40000.0f);
            break;
        case Mode::Wagon:
            if (S.method[m] == 5) reinsReset();
            else if (S.method[m] == 1) TASK::TASK_GO_TO_COORD_ANY_MEANS(pl, t.x, t.y, t.z, sp, 0, false, 0, -1.0f);
            else TASK::TASK_VEHICLE_DRIVE_TO_DESTINATION(pl, g_wagon, t.x, t.y, t.z, sp, S.wagonFlags, 0, S.arrive[m] * 0.5f, S.arrive[m], false);
            break;
        default: break;
    }
    TG_DEBUG("task: %s method %d speed %.2f to %.1f %.1f %.1f", modeName(g_mode), S.method[m], sp, t.x, t.y, t.z);
}

static void collectThreats(std::vector<Ped>& out, float range);

static void begin(Mode m, const Vector3& target) {
    Ped pl = player();
    g_mode = m;
    g_finishingWalk = false;
    // started while already riding fast: keep that pace instead of reining a gallop back to a trot (19.11: «когда я
    // бегу на лошади, включаю автопилот, он как будто врезается куда-то»)
    if (m == Mode::Horse && alive(g_horse)) {
        float v = ENTITY::GET_ENTITY_SPEED(g_horse);
        int pace = v > 10.5f ? 3 : (v > 6.5f ? 2 : (v > 2.5f ? 1 : -1));
        if (pace > g_stepNow[int(m)]) {
            TG_INFO("started at %.1f m/s: speed step %d -> %d", v, g_stepNow[int(m)] + 1, pace + 1);
            g_stepNow[int(m)] = pace;
        }
    }
    g_target = target;
    g_legScale = 1.0f;
    g_leg = nextLeg(pos(pl));
    g_legStart = dist2d(pos(pl), g_leg);
    g_health = ENTITY::GET_ENTITY_HEALTH(pl);
    g_horseHealth = g_horse ? ENTITY::GET_ENTITY_HEALTH(g_horse) : 0;
    g_healthAt = now();
    g_best = dist2d(pos(pl), g_leg);
    g_bestAt = now();
    g_stuckPos = pos(pl);
    g_tries = 0;
    g_moveSince = 0;
    g_armed = input::moveAmount() < 0.2f;
    g_ignored.clear();
    collectThreats(g_ignored, std::max(S.predatorRange, S.threatRange));
    g_nextLineTry = 0;  // the GPS line from the first tick (lineTick)
    issue();
    if (S.cinematic) {
        CAMERA::SET_CINEMATIC_MODE_ACTIVE(true);
        g_cineOn = true;
    }
    float d = dist2d(pos(pl), g_target);
    notice(str::format(lang::t(g_override ? "start_test" : "start"), {{"km", kmText(d)}, {"speed", speedText(m)}}));
    TG_INFO("start %s to %.1f %.1f (%.0f m), leg %.1f %.1f, %zu threats already near (ignored)", modeName(m), g_target.x,
            g_target.y, d, g_leg.x, g_leg.y, g_ignored.size());
}

static void end(const char* why, bool showNotice = true) {
    Ped pl = player();
    Mode was = g_mode;
    g_mode = Mode::Off;
    g_override = false;
    g_routeMode = false;
    if (was == Mode::Horse && S.method[int(Mode::Horse)] == 1 && alive(g_horse)) TASK::CLEAR_PED_TASKS(g_horse, false, false);
    if (was == Mode::Horse && S.method[int(Mode::Horse)] == 4 && alive(g_horse)) TASK::CLEAR_PED_TASKS(g_horse, false, false);
    TASK::CLEAR_PED_TASKS(pl, false, false);
    input::padRelease();
    gpsline::stop();
    if (g_cineOn) {
        CAMERA::SET_CINEMATIC_MODE_ACTIVE(false);
        g_cineOn = false;
    }
    TG_INFO("stop (%s), %s, %.0f m left", why, modeName(was), dist2d(pos(pl), g_target));
    if (showNotice) notice(lang::t(why));
}

// ------------------------------------------------------------------------------------------------ danger
static bool ignored(Ped p) { return std::find(g_ignored.begin(), g_ignored.end(), p) != g_ignored.end(); }

static bool isPredator(Ped p) {
    static const Hash kPredators = MISC::GET_HASH_KEY("REL_WILD_ANIMAL_PREDATOR");
    return PED::GET_PED_RELATIONSHIP_GROUP_HASH(p) == kPredators;
}

// every ped that would stop the autopilot right now: predators within PredatorRange, anyone fighting Arthur nearby
static void collectThreats(std::vector<Ped>& out, float range) {
    static int peds[512];
    int n = worldGetAllPeds(peds, 512);
    Ped pl = player();
    Vector3 me = pos(pl);
    for (int i = 0; i < n; ++i) {
        Ped p = peds[i];
        if (p == pl || p == g_horse || !alive(p)) continue;
        float d = dist(pos(p), me);
        if (d > range) continue;
        if ((isPredator(p) && d <= S.predatorRange) || PED::IS_PED_IN_COMBAT(p, pl)) out.push_back(p);
    }
}

static const char* danger() {
    Ped pl = player();
    // a hit, not the slow drain of an empty health core (17.11: −1 every ~10 s stopped a long ride as «hurt»):
    // compare with the level of up to a second ago
    int h = ENTITY::GET_ENTITY_HEALTH(pl);
    int hh = g_horse && alive(g_horse) ? ENTITY::GET_ENTITY_HEALTH(g_horse) : 0;
    if (h < g_health - S.damage) return "hurt";
    if (g_horse && hh < g_horseHealth - S.damage) return "horse_hurt";
    if (now() - g_healthAt >= 1000) {
        g_health = h;
        g_horseHealth = hh;
        g_healthAt = now();
    }
    if (now() < g_nextScan) return nullptr;
    g_nextScan = now() + 300;
    std::vector<Ped> threats;
    collectThreats(threats, std::max(S.predatorRange, S.threatRange));
    for (Ped p : threats) {
        if (ignored(p)) continue;
        bool pred = isPredator(p);
        TG_INFO("threat: %s ped %d model 0x%08X at %.0f m, in combat %d", pred ? "predator" : "fighter", p,
                ENTITY::GET_ENTITY_MODEL(p), dist(pos(p), pos(pl)), int(PED::IS_PED_IN_COMBAT(p, pl)));
        return PED::IS_PED_IN_COMBAT(p, pl) ? "attack" : "predator";
    }
    return nullptr;
}

// ------------------------------------------------------------------------------------------------ tick
static void logLine() {
    Ped pl = player();
    Vector3 me = pos(pl);
    Entity mover = g_mode == Mode::Horse && g_horse ? g_horse : (g_mode == Mode::Wagon && g_wagon ? g_wagon : pl);
    static const Hash kTasks[] = {MISC::GET_HASH_KEY("SCRIPT_TASK_GO_TO_COORD_ANY_MEANS"),
                                  MISC::GET_HASH_KEY("SCRIPT_TASK_FOLLOW_NAV_MESH_TO_COORD"),
                                  MISC::GET_HASH_KEY("SCRIPT_TASK_VEHICLE_DRIVE_TO_COORD")};
    // the companion dog (any non-human, non-horse member of Arthur's group)
    static int peds[512];
    int n = worldGetAllPeds(peds, 512);
    float dog = -1;
    int grp = PED::GET_PED_GROUP_INDEX(pl);
    for (int i = 0; i < n; ++i) {
        Ped p = peds[i];
        if (p == pl || !alive(p) || PED::IS_PED_HUMAN(p) || PED::_IS_THIS_MODEL_A_HORSE(ENTITY::GET_ENTITY_MODEL(p))) continue;
        if (PED::IS_PED_GROUP_MEMBER(p, grp, false)) { dog = dist(pos(p), me); break; }
    }
    TG_INFO("log: %s %.1f m/s, lane %.1f -> %.1f m (ahead %.0f), target %.0f m, leg %.0f m, at %.1f %.1f %.1f, heading %.0f want %.0f cam %.0f, pt %zu/%zu, "
            "tasks %d/%d/%d, horse task %d, dog %.0f m, %s",
            modeName(g_mode), ENTITY::GET_ENTITY_SPEED(mover), R.lane, R.laneTarget, R.laneAhead, dist2d(me, g_target), dist2d(me, g_leg), me.x, me.y, me.z,
            ENTITY::GET_ENTITY_HEADING(mover), R.want, R.cam, R.idx, R.pts.size(),
            TASK::GET_SCRIPT_TASK_STATUS(pl, kTasks[0], true), TASK::GET_SCRIPT_TASK_STATUS(pl, kTasks[1], true),
            TASK::GET_SCRIPT_TASK_STATUS(pl, kTasks[2], true),
            g_horse ? TASK::GET_SCRIPT_TASK_STATUS(g_horse, kTasks[1], true) : -1, dog, input::describe().c_str());
}

// The GPS line: on horseback and in a wagon, to the map waypoint, the horse follows the red line point by point; the
// line's start far off (Arthur away from any road) is reached by legs first; where the line ends short of the
// waypoint (a waypoint off the road) or the route goes away, legs take over again
static bool lineWanted() {
    if ((g_mode != Mode::Horse && g_mode != Mode::Wagon) || !S.gpsLine) return false;
    if (g_routeMode) return true;
    Vector3 w;  // the GPS route leads to the map waypoint: a test target elsewhere has no line
    return waypoint(w) && dist2d(w, g_target) < 5.0f;
}

static void lineTick() {
    Ped pl = player();
    Vector3 me = pos(pl);
    if (!gpsline::active()) {
        if (now() < g_nextLineTry || !lineWanted() || dist2d(me, g_target) < 60.0f) return;
        g_nextLineTry = now() + 5000;
        if (!gpsline::start(me, g_target)) return;
        reinsReset();
    }
    gpsline::tick(me);
    bool end = gpsline::done(me), gone = gpsline::lost();
    if (g_routeMode && (end || gone)) {  // a job route has no waypoint to go on to: its end is the arrival
        if (end && g_mode == Mode::Horse && S.method[int(g_mode)] == 5) g_postBrakeUntil = now() + 700;
        ::tg::autopilot::end(end ? "arrived" : "route_gone");
        return;
    }
    if (end || gone) {
        TG_INFO("gps line: off (%s), legs from here", end ? "the line ends short of the waypoint" : "the route went away");
        gpsline::stop();
        g_nextLineTry = now() + (end ? 60000 : 5000);
        g_leg = nextLeg(me);
        g_legStart = dist2d(me, g_leg);
        g_best = g_legStart;
        reinsReset();
        return;
    }
    Vector3 pt;
    if (now() < g_detourUntil || !gpsline::nextPoint(me, pt)) return;  // a detour runs its course first
    // the line's start far away (Arthur off the roads): a leg of LegLength toward it, the navmesh is only there near him
    float d = dist2d(me, pt), len = std::max(60.0f, S.legLength);
    if (d > len) {
        Vector3 p(me.x + (pt.x - me.x) * len / d, me.y + (pt.y - me.y) * len / d, me.z);
        pt = withGround(p, me.z);
    }
    if (dist2d(pt, g_leg) > 1.0f) {
        g_leg = pt;
        g_best = std::min(g_best, dist2d(me, g_leg));
    }
}

static void tryStart() {
    Ped pl = player();
    Player id = PLAYER::PLAYER_ID();
    if (!PLAYER::IS_PLAYER_CONTROL_ON(id) || PLAYER::IS_PLAYER_FREE_AIMING(id) || PLAYER::IS_PLAYER_TARGETTING_ANYTHING(id)) {
        TG_INFO("toggle ignored: control %d, aiming %d, targeting %d", int(PLAYER::IS_PLAYER_CONTROL_ON(id)),
                int(PLAYER::IS_PLAYER_FREE_AIMING(id)), int(PLAYER::IS_PLAYER_TARGETTING_ANYTHING(id)));
        return;
    }
    Mode m = detectMode(pl, g_horse, g_wagon);
    if (m == Mode::Off) return;
    Vector3 t;
    g_routeMode = false;
    if (!waypoint(t)) {
        // no waypoint: a route the game draws for a job (a prisoner to the sheriff, a mission point) - along it to its end
        Vector3 end;
        float len = 0;
        Vector3 me = pos(pl);
        Entity mover = m == Mode::Wagon ? Entity(g_wagon) : (m == Mode::Horse ? Entity(g_horse) : Entity(pl));
        if ((m == Mode::Horse || m == Mode::Wagon) && S.gpsLine &&
            gpsline::findEnd(me, ENTITY::GET_ENTITY_HEADING(mover), end, len) && dist2d(me, end) > 60.0f) {
            g_override = false;
            g_routeMode = true;
            begin(m, withGround(end, me.z));
            notice(str::format(lang::t("start_route"), {{"km", kmText(len)}, {"speed", speedText(g_mode)}}));
            return;
        }
        notice(lang::t("no_waypoint"));
        return;
    }
    g_override = false;
    begin(m, withGround(t, pos(pl).z));
}


void tick() {
    Ped pl = player();
    if (!alive(pl)) {
        if (running()) end("off", false);
        return;
    }
    if (input::togglePressed()) {
        if (running()) end("off");
        else tryStart();
    }
    if (!running()) {
        if (now() < g_postBrakeUntil && kHorseStop) PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, kHorseStop, 1.0f);
        return;
    }
    int m = int(g_mode);
    if (input::speedPressed()) {
        g_stepNow[m] = (g_stepNow[m] + 1) % stepCount(g_mode);
        notice(str::format(lang::t("speed"), {{"speed", speedText(g_mode)}}));
        issue();
    }
    if (now() < g_logUntil && now() >= g_nextLog) {
        g_nextLog = now() + 500;
        logLine();
    }
    // the player takes the reins: a stick (or WASD) held past the threshold
    float mv = input::moveAmount();
    if (mv < 0.2f) g_armed = true;
    if (S.stopOnTakeover && g_armed && mv > S.takeover) {
        if (!g_moveSince) g_moveSince = now();
        if (now() - g_moveSince >= S.takeoverMs) return end("takeover");
    } else {
        g_moveSince = 0;
    }
    // The alternate walking task can try to take a passing coach.
    if (g_mode == Mode::Foot && S.method[m] == 1 && PED::IS_PED_JACKING(pl)) return end("off");
    // still riding / driving the way it started
    Ped horse;
    Vehicle wagon;
    Mode cur = detectMode(pl, horse, wagon);
    if (cur != g_mode) {
        if (g_mode == Mode::Horse) return end("thrown");
        if (g_mode == Mode::Wagon) return end("left_wagon");
        if (cur == Mode::Off) return end("off");  // a passenger has nothing to steer, but can still have a walking task
        // started on foot and got on a horse or a wagon: carry on that way
        g_mode = cur;
        g_horse = horse;
        g_wagon = wagon;
        g_horseHealth = horse ? ENTITY::GET_ENTITY_HEALTH(horse) : 0;
        TG_INFO("mode change foot -> %s", modeName(cur));
        issue();
        return;
    }
    if (S.stopOnDanger) {
        if (const char* why = danger()) return end(why);
    }
    // the horse bolts (something scared it): let go at once — steering a bolting horse back toward the waypoint spun it
    // and threw Arthur at 6-9 m/s near Saint Denis, twice (18.11)
    if (g_mode == Mode::Horse && alive(g_horse) && PED::IS_PED_FLEEING(g_horse)) {
        static int peds[256];
        int n = worldGetAllPeds(peds, 256);
        Vector3 me = pos(pl);
        for (int i = 0; i < n; ++i) {
            Ped p = peds[i];
            if (p == pl || p == g_horse || !alive(p) || dist(pos(p), me) > 30.0f) continue;
            TG_INFO("spooked: ped %d model 0x%08X at %.0f m, rel 0x%08X", p, ENTITY::GET_ENTITY_MODEL(p), dist(pos(p), me),
                    PED::GET_PED_RELATIONSHIP_GROUP_HASH(p));
        }
        return end("spooked");
    }
    // a scared horse stopped dead, spun round and bucked Arthur off twice near Saint Denis (18.11): no bucking while
    // the autopilot rides (re-armed every 2 s, it lapses ~10 s after a stop)
    static int nextBuckGuard = 0;
    if (g_mode == Mode::Horse && S.noBucking && alive(g_horse) && now() >= nextBuckGuard) {
        nextBuckGuard = now() + 2000;
        PLAYER::SET_MIN_TIME_BEFORE_HORSE_BUCKING(g_horse, 10000);
    }
    lineTick();
    if (g_mode == Mode::Horse && S.method[m] == 5 && alive(g_horse)) reinsDrive(g_horse, Mode::Horse);
    if (g_mode == Mode::Wagon && S.method[m] == 5 && exists(g_wagon)) reinsDrive(g_wagon, Mode::Wagon);
    if (now() < g_nextCheck) return;
    g_nextCheck = now() + 500;
    // the waypoint moved or went away; on a job route a waypoint set meanwhile takes over
    if (g_routeMode) {
        Vector3 w;
        if (waypoint(w)) {
            g_routeMode = false;
            TG_INFO("a waypoint set on the job route: to the waypoint now");
        }
    }
    if (!g_override && !g_routeMode) {
        Vector3 w;
        if (!waypoint(w)) {
            // The game clears the marker at 10 m. Keep walking to the door even if the path bends away again.
            if (g_mode != Mode::Foot || (!g_finishingWalk && dist2d(pos(pl), g_target) > 10.0f)) return end("waypoint_gone");
            if (!g_finishingWalk) TG_DEBUG("foot: waypoint cleared near the destination, finishing the walk");
            g_finishingWalk = true;
        } else if (g_finishingWalk || dist2d(w, g_target) > (g_mode == Mode::Foot ? 0.1f : 5.0f)) {
            // A small map edit can move a walking destination outside its arrival radius.
            g_finishingWalk = false;
            g_target = withGround(w, pos(pl).z);
            if (g_mode == Mode::Foot) g_legScale = 1.0f;
            gpsline::stop();
            g_nextLineTry = 0;
            g_leg = nextLeg(pos(pl));
            g_best = dist2d(pos(pl), g_leg);
            g_legStart = g_best;
            g_bestAt = now();
            g_tries = 0;
            issue();
            notice(str::format(lang::t("start"), {{"km", kmText(dist2d(pos(pl), g_target))}, {"speed", speedText(g_mode)}}));
        }
    }
    Vector3 me = pos(pl);
    if (dist2d(me, g_target) <= S.arrive[m]) {
        if (!g_override && S.clearWaypoint && MAP::IS_WAYPOINT_ACTIVE()) MAP::SET_WAYPOINT_OFF();
        if (g_mode == Mode::Horse && S.method[m] == 5) g_postBrakeUntil = now() + 700;
        return end(g_mode == Mode::Foot ? "arrived_foot" : "arrived");
    }
    // legs: the next one when this one is nearly done
    float legLeft = dist2d(me, g_leg);
    bool detour = now() < g_detourUntil && legLeft > 8.0f;  // a detour runs to its end (or 20 s) before the next leg
    // Usually start the next leg two thirds of the way there. At a sharp turn, stay on the street until the corner.
    float reach = g_mode == Mode::Foot && g_walkTurn ? 7.0f : std::max(10.0f, g_legStart * 0.35f);
    if (!gpsline::active() && S.legLength > 0 && !detour && legLeft < reach && dist2d(g_leg, g_target) > 1.0f) {
        g_legScale = std::min(1.0f, g_legScale * 1.5f);  // a leg done: longer again, step by step
        g_leg = nextLeg(me);
        g_best = dist2d(me, g_leg);
        g_legStart = g_best;
        issue();
        TG_DEBUG("next leg %.1f %.1f, %.0f m", g_leg.x, g_leg.y, g_best);
        return;
    }
    // stuck: no progress for StuckMs → the task again; after StuckTries, the player takes over
    if (dist2d(me, g_stuckPos) > 4.0f) {
        g_stuckPos = me;
        g_bestAt = now();
        if (legLeft < g_best - 2.0f) {
            g_best = legLeft;
            g_tries = 0;
        }
    } else if (now() - g_bestAt > S.stuckMs) {
        // A shop can take control mid-walk. Leave the menu to the player and keep the waypoint.
        if (g_mode == Mode::Foot && UIAPPS::IS_UIAPP_ACTIVE_BY_HASH(hash("shop_menu"))) return end("shop_menu", false);
        if (++g_tries > S.stuckTries) return end("stuck");
        TG_INFO("no progress for %d ms (%.0f m left), try %d", S.stuckMs, legLeft, g_tries);
        g_bestAt = now();
        if (g_mode == Mode::Foot) {
            TG_INFO("foot: at %.1f %.1f %.1f to %.1f %.1f %.1f, speed %.2f desired %.2f, control %d, collision %d, task %d",
                    me.x, me.y, me.z, g_leg.x, g_leg.y, g_leg.z, ENTITY::GET_ENTITY_SPEED(pl),
                    TASK::GET_PED_DESIRED_MOVE_BLEND_RATIO(pl), PLAYER::IS_PLAYER_CONTROL_ON(PLAYER::PLAYER_ID()),
                    ENTITY::HAS_ENTITY_COLLIDED_WITH_ANYTHING(pl), TASK::GET_SCRIPT_TASK_STATUS(pl, hash(
                    S.method[m] == 1 ? "SCRIPT_TASK_GO_TO_COORD_ANY_MEANS" : "SCRIPT_TASK_FOLLOW_NAV_MESH_TO_COORD"), true));
            // If the route is missing or still being drawn, a long leg can land somewhere unreachable.
            // Replan closer to Arthur instead of asking for the same point on every retry.
            if (dist2d(g_leg, g_target) > 1.0f && g_legScale > 0.3f) {
                g_legScale *= 0.5f;
                g_leg = nextLeg(me);
                g_legStart = g_best = dist2d(me, g_leg);
                g_stuckPos = me;
                TG_DEBUG("shorter walking leg %.1f %.1f (%.0f m from Arthur)", g_leg.x, g_leg.y, g_legStart);
            } else {
                g_leg = footDestination(g_leg, me, true);
            }
        }
        if (S.method[m] == 5 && g_mode != Mode::Foot) {
            // back away 1.5 s, then a detour 40 m off: 90° right, 90° left, 150° right, 150° left
            static const float kSides[4] = {-90.0f, 90.0f, -150.0f, 150.0f};
            float side = kSides[(g_tries - 1) % 4];
            float a = (headingTo(me, g_target) + side) * 0.0174533f;
            g_leg = withGround(Vector3(me.x - std::sin(a) * 40.0f, me.y + std::cos(a) * 40.0f, me.z), me.z);
            reinsReset();
            R.backUntil = now() + 1500;
            g_best = dist2d(me, g_leg);
            g_detourUntil = now() + 20000;
            g_legStart = g_best;
            TG_INFO("detour to %.1f %.1f (%.0f deg)", g_leg.x, g_leg.y, side);
        } else {
            issue();
        }
    }
}

std::string state() {
    char buf[160];
    std::snprintf(buf, sizeof buf, "%s step %d, target %.0f %.0f, %.0f m", modeName(g_mode), g_stepNow[int(g_mode)] + 1,
                  g_target.x, g_target.y, running() ? dist2d(pos(player()), g_target) : 0.0f);
    return buf;
}

void startTo(const Vector3& target) {
    if (running()) end("off", false);
    Mode m = detectMode(player(), g_horse, g_wagon);
    if (m == Mode::Off) return;
    g_override = true;
    begin(m, withGround(target, pos(player()).z));
}

void stopNow() {
    if (running()) end("off");
}

void setMethod(Mode m, int method) {
    S.method[int(m)] = method;
    if (running() && g_mode == m) issue();
}

void testSpur(int periodMs, int pressMs, bool hold) {
    S.flatSpurMs = periodMs;
    S.flatPressMs = pressMs;
    S.flatHold = hold;
    R.topV = 0;
    TG_INFO("flat out spur: a press of %d ms every %d ms, hold %d", pressMs, periodMs, int(hold));
}

void setStep(int step) {
    for (int i = 0; i < 4; ++i) g_stepNow[i] = std::min(stepCount(Mode(i)) - 1, std::max(0, step - 1));
    if (running()) issue();
}

void setSteerCamera(bool camera) { S.steerCamera = camera; }

bool pathPointAhead(float metres, float side, Vector3& out) {
    if (!running()) return false;
    Vector3 me = pos(player());
    float ps, pd, tx, ty, x, y;
    if (!g_trafficFrame.project(me.x, me.y, ps, pd, tx, ty) || !g_trafficFrame.pointAt(ps + metres, x, y, tx, ty)) return false;
    out = Vector3(x + ty * side, y - tx * side, me.z);
    return true;
}

void logFor(int seconds) { g_logUntil = now() + seconds * 1000; }

}  // namespace tg::autopilot
