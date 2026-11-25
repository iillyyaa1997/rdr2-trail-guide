#ifdef TG_TEST
#include "mod/testhooks.h"

#include <cmath>
#include <string>
#include <vector>

#include "core/fs.h"
#include "core/log.h"
#include "core/strutil.h"
#include "mod/autopilot.h"
#include "mod/gpsline.h"
#include "mod/game.h"
#include "mod/input.h"
#include "sdk/natives.gen.h"

namespace tg::testhooks {

using namespace game;

std::string asiDir();  // main.cpp

static std::vector<Ped> g_spawned;
struct Fake {
    Hash control;
    float value;
    int until;
};
static std::vector<Fake> g_fakes;  // control values pushed every frame (input simulation tests)
static int g_path = 0, g_pathAt = 0;
static int g_xstickUntil = 0;
static std::vector<Vehicle> g_vehicles;
static int g_ctlUntil = 0, g_ctlNext = 0;

static void run(const std::vector<std::string>& a) {
    const std::string& cmd = a[0];
    auto num = [&](size_t i, double def) { double v; return i < a.size() && str::parseFloat(a[i], v) ? v : def; };
    Ped pl = player();
    Vector3 p = pos(pl);
    float hd = ENTITY::GET_ENTITY_HEADING(pl) * 3.14159265f / 180.0f;
    Vector3 fwd(-std::sin(hd), std::cos(hd), 0);
    if (cmd == "go" && a.size() >= 3) {
        autopilot::startTo(Vector3(float(num(1, 0)), float(num(2, 0)), p.z));
    } else if (cmd == "ahead") {
        // ahead <metres> [degrees to the right]
        float m = float(num(1, 100)), deg = float(num(2, 0)) * 3.14159265f / 180.0f;
        Vector3 d(fwd.x * std::cos(deg) + fwd.y * std::sin(deg), fwd.y * std::cos(deg) - fwd.x * std::sin(deg), 0);
        autopilot::startTo(add(p, scale(d, m)));
    } else if (cmd == "stop") {
        autopilot::stopNow();
    } else if (cmd == "line") {
        TG_INFO("test: gps line active %d: %s", int(gpsline::active()), gpsline::describe().c_str());
    } else if (cmd == "method" && a.size() >= 3) {
        autopilot::Mode m = a[1] == "foot" ? autopilot::Mode::Foot : a[1] == "wagon" ? autopilot::Mode::Wagon : autopilot::Mode::Horse;
        autopilot::setMethod(m, int(num(2, 0)));
        TG_INFO("test: method %s %d", a[1].c_str(), int(num(2, 0)));
    } else if (cmd == "spur") {
        // spur <period ms> [press ms] [hold 0|1]: the flat-out spur rhythm, to find the fastest (24.11)
        autopilot::testSpur(int(num(1, 450)), int(num(2, 100)), num(3, 0) != 0);
    } else if (cmd == "step") {
        autopilot::setStep(int(num(1, 2)));
    } else if (cmd == "log") {
        autopilot::logFor(int(num(1, 30)));
    } else if (cmd == "toggle") {
        input::fakeToggle();
    } else if (cmd == "cycle") {
        input::fakeSpeed();
    } else if (cmd == "state") {
        TG_INFO("test: %s", autopilot::state().c_str());
    } else if (cmd == "ctl") {
        g_ctlUntil = now() + int(num(1, 15) * 1000);
    } else if (cmd == "route") {
        // route <x> <y> | route off: a job-like GPS route without a waypoint (the game's multi route, as missions draw)
        if (a.size() > 1 && a[1] == "off") {
            MAP::CLEAR_GPS_MULTI_ROUTE();
            TG_INFO("test: route off");
        } else if (a.size() >= 3) {
            float x = float(num(1, 0)), y = float(num(2, 0));
            MAP::START_GPS_MULTI_ROUTE(MISC::GET_HASH_KEY("COLOR_YELLOW"), false, true);  // not re-routed from Arthur as he rides (25.11)
            MAP::ADD_POINT_TO_GPS_MULTI_ROUTE(p.x, p.y, p.z, false);
            MAP::ADD_POINT_TO_GPS_MULTI_ROUTE(x, y, p.z, false);
            MAP::SET_GPS_MULTI_ROUTE_RENDER(true);
            scriptWait(500);
            Vector3 c;
            bool has = MAP::_FIND_CLOSEST_GPS_POSITION(p.x, p.y, p.z, &c);
            TG_INFO("test: route to %.0f %.0f, the game sees a GPS line %d (closest %.0f m)", x, y, int(has), has ? dist2d(c, p) : -1.0f);
        }
    } else if (cmd == "wp") {
        Vector3 w = MAP::_GET_WAYPOINT_COORDS();
        TG_INFO("test: waypoint active %d at %.1f %.1f %.1f, %.0f m", int(MAP::IS_WAYPOINT_ACTIVE()), w.x, w.y, w.z, dist2d(w, p));
    } else if (cmd == "pos") {
        TG_INFO("test: Arthur %.2f %.2f %.2f heading %.0f, mounted %d, in vehicle %d, health %d", p.x, p.y, p.z,
                ENTITY::GET_ENTITY_HEADING(pl), int(PED::IS_PED_ON_MOUNT(pl)), int(PED::IS_PED_IN_ANY_VEHICLE(pl, false)),
                ENTITY::GET_ENTITY_HEALTH(pl));
    } else if (cmd == "tpg" && a.size() >= 3) {
        // tpg <x> <y> [horse]: Arthur to the ground at x,y; 'horse' brings the saddle horse beside him
        float x = float(num(1, 0)), y = float(num(2, 0)), z = 0;
        ENTITY::SET_ENTITY_COORDS(pl, x, y, 1000.0f, false, false, false, true);
        ENTITY::FREEZE_ENTITY_POSITION(pl, true);
        bool ok = groundZ(x, y, z, 5000);
        ENTITY::FREEZE_ENTITY_POSITION(pl, false);
        if (!ok) z = 120.0f;
        ENTITY::SET_ENTITY_COORDS(pl, x, y, z + 0.5f, false, false, false, true);
        TG_INFO("test: tpg %.1f %.1f -> ground %.2f (%s)", x, y, z, ok ? "found" : "NOT found");
        Ped horse = PLAYER::_GET_SADDLE_HORSE_FOR_PLAYER(PLAYER::PLAYER_ID());
        if (a.size() > 3 && a[3] == "horse" && alive(horse))
            ENTITY::SET_ENTITY_COORDS(horse, x + 3, y, z + 0.5f, false, false, false, true);
    } else if (cmd == "mount") {
        Ped horse = PLAYER::_GET_SADDLE_HORSE_FOR_PLAYER(PLAYER::PLAYER_ID());
        if (alive(horse)) {
            if (dist(pos(horse), p) > 6) ENTITY::SET_ENTITY_COORDS(horse, p.x + 3, p.y, p.z, false, false, false, true);
            // the horse did not come (far, not streamed): mounting would carry Arthur to it, away from the start
            if (dist(pos(horse), p) > 15) { TG_INFO("test: mount: the horse is %.0f m away, not mounting", dist(pos(horse), p)); return; }
            PED::SET_PED_ONTO_MOUNT(pl, horse, -1, true);
        }
        TG_INFO("test: mount horse %d -> mounted %d", horse, int(PED::IS_PED_ON_MOUNT(pl)));
    } else if (cmd == "dismount") {
        TASK::TASK_DISMOUNT_ANIMAL(pl, 0, 0, 0, 0, 0);
    } else if (cmd == "rider") {
        // rider [metres] [side m]: an oncoming rider on the road ahead, riding at Arthur (traffic avoidance, 25.11)
        Vector3 r(fwd.y, -fwd.x, 0);
        Vector3 at = add(add(p, scale(fwd, float(num(1, 80)))), scale(r, float(num(2, 0))));
        Ped h = spawnPed("A_C_Horse_KentuckySaddle_Black", at, 0);
        Ped m = spawnPed("A_M_M_RANCHER_01", add(at, Vector3(1, 0, 0)), 0);
        if (h && m) {
            g_spawned.push_back(h);
            g_spawned.push_back(m);
            PED::SET_PED_ONTO_MOUNT(m, h, -1, true);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(m, true);
            if (a.size() > 3 && a[3] == "pass") {
                // rider <m> <side> pass: rides straight down its lane past Arthur (traffic v3 test, 25.11)
                Vector3 to = add(add(p, scale(fwd, -150.0f)), scale(r, float(num(2, 0))));
                TASK::TASK_GO_STRAIGHT_TO_COORD(m, to.x, to.y, to.z, float(num(4, 2.0)), -1, 0.0f, 1.0f, 0);
            } else {
                TASK::TASK_GO_TO_ENTITY(m, pl, -1, 2.0f, 2.0f, 0, 0);
            }
        }
        TG_INFO("test: rider %d on horse %d at %.0f m ahead, %.0f m to the side%s", m, h, num(1, 80), num(2, 0),
                a.size() > 3 && a[3] == "pass" ? ", passing down its lane" : "");
    } else if (cmd == "onpath") {
        // onpath man|rider|wagon <metres along the path> <side m> [speed]: a road user ON the autopilot's path ahead;
        // a rider or a wagon comes down the path toward Arthur (traffic v3 tests, 25.11)
        Vector3 at, back;
        if (a.size() < 4 || !autopilot::pathPointAhead(float(num(2, 80)), float(num(3, 0)), at)) {
            TG_INFO("test: onpath - no path (autopilot not running?)");
            return;
        }
        float z = at.z;
        if (groundZ(at.x, at.y, z, 2000)) at.z = z;
        back = add(p, Vector3(0, 0, 0));
        Vector3 r(fwd.y, -fwd.x, 0);
        back = add(back, scale(r, float(num(3, 0))));
        Ped m = 0;
        if (a[1] == "man") {
            m = spawnPed("A_M_M_RANCHER_01", at, 0);
            if (m) { g_spawned.push_back(m); PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(m, true); TASK::TASK_STAND_STILL(m, -1); }
        } else if (a[1] == "rider") {
            Ped h = spawnPed("A_C_Horse_KentuckySaddle_Black", at, 0);
            m = spawnPed("A_M_M_RANCHER_01", add(at, Vector3(1, 0, 0)), 0);
            if (h && m) {
                g_spawned.push_back(h);
                g_spawned.push_back(m);
                PED::SET_PED_ONTO_MOUNT(m, h, -1, true);
                PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(m, true);
                TASK::TASK_GO_TO_COORD_ANY_MEANS(m, back.x, back.y, back.z, float(num(4, 3.0)), 0, false, 0, -1.0f);
            }
        }
        TG_INFO("test: onpath %s %d at %.0f m along the path, %.1f m to the side", a[1].c_str(), m, num(2, 80), num(3, 0));
    } else if (cmd == "man") {
        // man [metres] [side m]: a man standing on the road ahead (traffic v3 test, 25.11)
        Vector3 r(fwd.y, -fwd.x, 0);
        Vector3 at = add(add(p, scale(fwd, float(num(1, 60)))), scale(r, float(num(2, 0))));
        float z = at.z;
        if (groundZ(at.x, at.y, z, 2000)) at.z = z;
        Ped m = spawnPed("A_M_M_RANCHER_01", at, 0);
        if (m) {
            g_spawned.push_back(m);
            PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(m, true);
            TASK::TASK_STAND_STILL(m, -1);
        }
        TG_INFO("test: man %d standing %.0f m ahead, %.1f m to the side", m, num(1, 60), num(2, 0));
    } else if (cmd == "wolf" || cmd == "cougar" || cmd == "bandit") {
        const char* model = cmd == "wolf" ? "A_C_Wolf" : cmd == "cougar" ? "A_C_Cougar_01" : "G_M_M_UniBanditos_01";
        Ped s = spawnPed(model, add(p, scale(fwd, float(num(1, 25)))), 0);
        if (s) {
            g_spawned.push_back(s);
            if (cmd == "bandit") {
                WEAPON::GIVE_WEAPON_TO_PED(s, MISC::GET_HASH_KEY("WEAPON_REVOLVER_CATTLEMAN"), 50, true, false, 0, false, 0.5f, 1.0f, 0, false, 0.0f, false);
                TASK::TASK_COMBAT_PED(s, pl, 0, 16);
            }
        }
        TG_INFO("test: %s %d at %.0f m", model, s, num(1, 25));
    } else if (cmd == "killpeds" && a.size() >= 2) {  // a hideout test: every human within R m dies (not Arthur)
        float r = float(num(1, 60));
        static int peds[512];
        int n = worldGetAllPeds(peds, 512), k = 0;
        for (int i = 0; i < n; ++i) {
            Ped q = peds[i];
            if (q == pl || !alive(q) || !PED::IS_PED_HUMAN(q) || dist(pos(q), p) > r) continue;
            ENTITY::SET_ENTITY_HEALTH(q, 0, 0);
            ++k;
        }
        TG_INFO("test: killed %d humans within %.0f m", k, r);
    } else if (cmd == "peds" && a.size() >= 2) {  // list humans within R m: model, group, distance
        float r = float(num(1, 60));
        static int peds[512];
        int n = worldGetAllPeds(peds, 512);
        for (int i = 0; i < n; ++i) {
            Ped q = peds[i];
            if (q == pl || !alive(q) || !PED::IS_PED_HUMAN(q) || dist(pos(q), p) > r) continue;
            TG_INFO("test: ped %d model 0x%08X group 0x%08X at %.0f m", q, ENTITY::GET_ENTITY_MODEL(q),
                    PED::GET_PED_RELATIONSHIP_GROUP_HASH(q), dist(pos(q), p));
        }
    } else if (cmd == "clean") {
        for (Ped& s : g_spawned)
            if (exists(s)) PED::DELETE_PED(&s);
        g_spawned.clear();
        for (Vehicle& v : g_vehicles)
            if (exists(v)) VEHICLE::DELETE_VEHICLE(&v);
        g_vehicles.clear();
    } else if (cmd == "wagon") {
        const char* model = a.size() > 1 ? a[1].c_str() : "CART01";
        Hash h = MISC::GET_HASH_KEY(model);
        if (loadModel(h, 5000)) {
            Vector3 at = add(p, scale(fwd, 6));
            Vehicle v = VEHICLE::CREATE_VEHICLE(h, at.x, at.y, at.z, ENTITY::GET_ENTITY_HEADING(pl), false, false, false, false);
            STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED(h);
            if (v) {
                g_vehicles.push_back(v);
                PED::SET_PED_INTO_VEHICLE(pl, v, -1);
            }
            TG_INFO("test: wagon %s %d, driver %d", model, v, v ? int(VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) == pl) : 0);
        } else {
            TG_INFO("test: wagon model %s did not load", model);
        }
    } else if (cmd == "cine") {
        CAMERA::SET_CINEMATIC_MODE_ACTIVE(num(1, 1) != 0);
        TG_INFO("test: cinematic %d -> in cinematic %d", int(num(1, 1)), int(CAMERA::_IS_IN_CINEMATIC_MODE()));
    } else if (cmd == "time") {
        CLOCK::SET_CLOCK_TIME(int(num(1, 12)), 0, 0);
    } else if (cmd == "heal") {
        ENTITY::SET_ENTITY_HEALTH(pl, ENTITY::GET_ENTITY_MAX_HEALTH(pl, false), 0);
    } else if (cmd == "steer") {
        autopilot::setSteerCamera(a.size() < 2 || a[1] != "horse");
        TG_INFO("test: steer %s", a.size() < 2 || a[1] != "horse" ? "camera" : "horse");
    } else if (cmd == "xhook") {
        TG_INFO("test: pad hook %s", input::padHookInfo().c_str());
    } else if (cmd == "vpad") {
        // vpad 1|0: pad 0 reads as connected, so the autopilot's pad override drives the horse with no pad on (25.11)
        input::setFakePad(num(1, 1) != 0);
        TG_INFO("test: virtual pad %d", int(num(1, 1)));
    } else if (cmd == "xstick" && a.size() >= 3) {
        // xstick <lx> <ly> [seconds]: the pad override alone (no autopilot)
        input::padOverride(float(num(1, 0)), float(num(2, 1)), 0);
        g_xstickUntil = now() + int(num(3, 3) * 1000);
        TG_INFO("test: pad stick %.2f %.2f", num(1, 0), num(2, 1));
    } else if (cmd == "control") {
        // control <0|1> [flags]: SET_PLAYER_CONTROL (does a task on the mounted player drive the horse then?)
        PLAYER::SET_PLAYER_CONTROL(PLAYER::PLAYER_ID(), num(1, 1) != 0, int(num(2, 256)), false);
        TG_INFO("test: player control %d flags %d -> on %d", int(num(1, 1)), int(num(2, 256)), int(PLAYER::IS_PLAYER_CONTROL_ON(PLAYER::PLAYER_ID())));
    } else if (cmd == "mstate") {
        PLAYER::_SET_PLAYER_MOUNT_STATE_ACTIVE(PLAYER::PLAYER_ID(), num(1, 1) != 0);
        TG_INFO("test: mount state %d", int(num(1, 1)));
    } else if (cmd == "fake" && a.size() >= 4) {
        // fake <INPUT_NAME> <value> <seconds>: SET_CONTROL_VALUE_NEXT_FRAME every frame
        g_fakes.push_back({MISC::GET_HASH_KEY(a[1].c_str()), float(num(2, 1)), now() + int(num(3, 3) * 1000)});
        TG_INFO("test: fake %s = %.2f for %.1f s", a[1].c_str(), num(2, 1), num(3, 3));
    } else if (cmd == "path" && a.size() >= 3) {
        float x = float(num(1, 0)), y = float(num(2, 0)), z = p.z;
        float gz;
        if (MISC::GET_GROUND_Z_FOR_3D_COORD(x, y, 1000.0f, &gz, false)) z = gz;
        g_path = PATH::NAVMESH_REQUEST_PATH(pl, p.x, p.y, p.z, x, y, z, int(num(3, 0)));
        g_pathAt = now();
        TG_INFO("test: path request %d to %.1f %.1f %.1f", g_path, x, y, z);
    } else if (cmd == "gps" && a.size() >= 3) {
        Vector3 out;
        BOOL ok = MAP::_FIND_CLOSEST_GPS_POSITION(float(num(1, 0)), float(num(2, 0)), p.z, &out);
        TG_INFO("test: gps near %.1f %.1f -> %d %.1f %.1f %.1f (%.0f m)", num(1, 0), num(2, 0), int(ok), out.x, out.y, out.z,
                dist2d(out, Vector3(float(num(1, 0)), float(num(2, 0)), 0)));
    } else {
        TG_INFO("test: unknown '%s'", cmd.c_str());
    }
}

void tick() {
    if (g_xstickUntil && now() > g_xstickUntil) {
        g_xstickUntil = 0;
        input::padRelease();
    }
    for (size_t i = 0; i < g_fakes.size();) {
        if (now() > g_fakes[i].until) { g_fakes.erase(g_fakes.begin() + i); continue; }
        PAD::SET_CONTROL_VALUE_NEXT_FRAME(0, g_fakes[i].control, g_fakes[i].value);
        ++i;
    }
    if (g_path && now() - g_pathAt > 100) {
        int st = PATH::_NAVMESH_REQUESTED_PATH_QUERY_STATUS(g_path);
        if (PATH::_NAVMESH_REQUESTED_PATH_WAYPOINTS_FOUND(g_path) || now() - g_pathAt > 8000) {
            int n = PATH::_NAVMESH_REQUESTED_PATH_NUM_WAYPOINTS(g_path);
            TG_INFO("test: path %d status %d found %d, %d points after %d ms", g_path, st,
                    int(PATH::_NAVMESH_REQUESTED_PATH_WAYPOINTS_FOUND(g_path)), n, now() - g_pathAt);
            for (int i = 0; i < n && i < 60; ++i) {
                Vector3 w = PATH::_NAVMESH_REQUESTED_PATH_WAYPOINT_BY_INDEX(g_path, i);
                TG_INFO("test:   %d: %.1f %.1f %.1f", i, w.x, w.y, w.z);
            }
            g_path = 0;
        }
    }
    if (now() < g_ctlUntil && now() >= g_ctlNext) {
        g_ctlNext = now() + 500;
        TG_INFO("ctl: %s", input::describe().c_str());
    }
    static int next = 0;
    if (now() < next) return;
    next = now() + 1000;
    const std::string path = fs::join(asiDir(), "TrailGuide.test");
    std::string text;
    if (!fs::readFile(path, text)) return;
    fs::remove(path);
    for (auto& line : str::split(text, '\n')) {
        std::vector<std::string> args;
        for (auto& x : str::split(str::trim(line), ' '))
            if (!x.empty()) args.push_back(x);
        if (!args.empty()) {
            TG_INFO("test: > %s", str::trim(line).c_str());
            run(args);
        }
    }
}

}  // namespace tg::testhooks
#endif
