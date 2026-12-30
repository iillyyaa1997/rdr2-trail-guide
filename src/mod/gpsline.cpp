#include "mod/gpsline.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <vector>

#include "core/log.h"
#include "mod/game.h"
#include "sdk/natives.gen.h"

namespace tg::gpsline {

using namespace game;

// 12 m steps: with 30 m the straight run between two points cut the bends of a forest trail and the horse stood against
// a rock beside it (22.11, west of Valentine)
constexpr float kStep = 12.0f;    // the walk's step along the line
constexpr float kAhead = 200.0f;  // how far ahead of Arthur the line is kept walked
constexpr float kReach = 7.0f;    // a line point this close counts as reached
constexpr float kOnLine = 6.0f;   // Arthur this close to the line rides on it

static bool g_on = false, g_complete = false, g_onLine = false;
static Vector3 g_target, g_last, g_dir;
static std::deque<Vector3> g_ahead;  // walked points not reached yet
static std::vector<Vector3> g_seen;  // every walked point: the walk must not turn back along the line
static int g_nextCheck = 0, g_nextLog = 0, g_misses = 0, g_walked = 0, g_retraces = 0, g_offChecks = 0;

bool active() { return g_on; }

// the point of the live GPS route closest to p (false: no route)
static bool closest(const Vector3& p, Vector3& out) {
    out = Vector3();
    return MAP::_FIND_CLOSEST_GPS_POSITION(p.x, p.y, p.z, &out) && (out.x != 0.0f || out.y != 0.0f);
}

static bool nearSeen(const Vector3& q, float spacing) {
    for (const Vector3& s : g_seen)
        if (dist2d(s, q) < spacing) return true;
    return false;
}

// one step along the line: a guess kStep on from the walk's end (then turned 30°, 60° ... 180° either way, the line may
// bend or set off away from the waypoint) snapped onto the line; the first snap that moves on to a spot not walked yet
static bool walkStep(float spacing = kStep * 0.5f) {
    static const float kTurns[] = {0, 30, -30, 60, -60, 90, -90, 120, -120, 150, -150, 180};
    for (float a : kTurns) {
        float r = a * 0.0174533f, c = std::cos(r), s = std::sin(r);
        Vector3 guess(g_last.x + (g_dir.x * c - g_dir.y * s) * kStep, g_last.y + (g_dir.x * s + g_dir.y * c) * kStep, g_last.z);
        Vector3 q;
        if (!closest(guess, q)) return false;
        float m = dist2d(q, g_last);
        if (m < kStep * 0.4f || nearSeen(q, spacing)) continue;
        g_dir = Vector3((q.x - g_last.x) / m, (q.y - g_last.y) / m, 0.0f);
        g_last = q;
        g_seen.push_back(q);
        g_ahead.push_back(q);
        ++g_walked;
        return true;
    }
    return false;  // every way leads back: the end of the line
}

// a fresh walk from the line point closest to Arthur (the route starts there)
static bool retrace(const Vector3& me) {
    Vector3 c;
    if (!closest(me, c)) return false;
    g_ahead.clear();
    g_seen.clear();
    g_complete = false;
    g_walked = 0;
    g_last = c;
    float dx = g_target.x - c.x, dy = g_target.y - c.y, d = std::max(1.0f, std::hypot(dx, dy));
    g_dir = Vector3(dx / d, dy / d, 0.0f);
    g_seen.push_back(c);
    g_ahead.push_back(c);
    return true;
}

// On foot the game handles the path between points. Walk just one leg of the current GPS route,
// keeping the road height on bridges and leaving the continuous line follower off.
bool walkingLeg(const Vector3& me, const Vector3& target, float length, Vector3& out, bool& turn) {
    turn = false;
    if (g_on) return false;
    g_target = target;
    if (!retrace(me)) return false;
    const Vector3 start = g_last;
    // If we're already at the point on the line nearest the pin, sampling again can only
    // send us back the way we came. Let the usual road or cross-country leg take over.
    Vector3 end;
    if (closest(target, end) && dist2d(start, end) < kReach) {
        stop();
        return false;
    }
    float walked = dist2d(me, g_last);
    out = g_last;
    while (walked + kStep <= std::min(length, kAhead) && dist2d(g_last, target) > 15.0f) {
        // At the end of a short route, a turn back can land exactly halfway between two 12 m samples.
        // Count those midpoints as visited so the walking leg ends at the last point ahead.
        if (!walkStep(kReach)) break;
        // Aim at the corner before a turn of more than 60 degrees. A diagonal shortcut across
        // the block can lead through a shop door (the stable in Saint Denis).
        float approach = dist2d(start, out);
        float along = (out.x - start.x) * g_dir.x + (out.y - start.y) * g_dir.y;
        if (approach > 15.0f && along < 0.5f * approach) {
            turn = true;
            break;
        }
        walked += dist2d(out, g_last);
        out = g_last;
    }
    stop();
    float d = dist2d(me, out);
    return d > 15.0f && d <= length;
}

static float aheadLength(const Vector3& me) {
    if (g_ahead.empty()) return 0.0f;
    float len = dist2d(me, g_ahead.front());
    for (size_t i = 1; i < g_ahead.size(); ++i) len += dist2d(g_ahead[i - 1], g_ahead[i]);
    return len;
}

static void extend(const Vector3& me, int maxSteps) {
    for (int i = 0; i < maxSteps && !g_complete && aheadLength(me) < kAhead; ++i) {
        if (dist2d(g_last, g_target) < 15.0f || !walkStep()) {
            g_complete = true;
            TG_INFO("gps line: ends at %.1f %.1f, %.0f m from the waypoint (%d points walked)", g_last.x, g_last.y,
                    dist2d(g_last, g_target), g_walked);
        }
    }
}

bool findEnd(const Vector3& me, float headingDeg, Vector3& end, float& length) {
    Vector3 c;
    if (!closest(me, c)) return false;
    for (int attempt = 0; attempt < 2; ++attempt) {
        float a = (headingDeg + (attempt ? 180.0f : 0.0f)) * 0.0174533f;
        // the walk's state, kept apart from a running line
        g_seen.clear();
        g_last = c;
        g_dir = Vector3(-std::sin(a), std::cos(a), 0.0f);  // the game's heading: 0 north, 90 west
        g_seen.push_back(c);
        length = 0.0f;
        int steps = 0;
        Vector3 prev = c;
        while (steps < 1500 && walkStep()) {  // up to ~18 km
            length += dist2d(prev, g_last);
            prev = g_last;
            ++steps;
        }
        g_ahead.clear();
        if (steps >= 6 || dist2d(g_last, me) > 60.0f) {
            end = g_last;
            g_seen.clear();
            TG_INFO("gps line: the route without a waypoint ends at %.1f %.1f, %.0f m along it (%d points, %s)", end.x, end.y,
                    length, steps, attempt ? "behind Arthur's facing" : "the way he faces");
            return true;
        }
    }
    g_seen.clear();
    return false;
}

bool start(const Vector3& me, const Vector3& target) {
    stop();
    g_target = target;
    if (!retrace(me)) return false;
    g_on = true;
    g_misses = 0;
    g_retraces = 0;
    g_nextCheck = now() + 1000;
    g_nextLog = 0;
    g_onLine = dist2d(g_ahead.front(), me) < kOnLine;
    g_offChecks = 0;
    extend(me, 25);
    TG_INFO("gps line: starts %.0f m from Arthur at %.1f %.1f, %zu points ahead", dist2d(g_ahead.front(), me),
            g_ahead.front().x, g_ahead.front().y, g_ahead.size());
    return true;
}

void stop() {
    g_on = false;
    g_ahead.clear();
    g_seen.clear();
}

void tick(const Vector3& me) {
    if (!g_on) return;
    int t = now();
    if (t >= g_nextCheck) {
        g_nextCheck = t + 1000;
        Vector3 c;
        if (!closest(me, c)) {
            ++g_misses;
        } else {
            g_misses = 0;
            g_onLine = dist2d(c, me) < kOnLine;
            g_offChecks = g_onLine ? 0 : g_offChecks + 1;
            // the game draws a new route when Arthur leaves the old one (a detour, a wrong turn): the next point is no
            // longer on the line, so the walk starts over from where he is
            Vector3 f;
            if (!g_ahead.empty() && closest(g_ahead.front(), f) && dist2d(f, g_ahead.front()) > 8.0f) {
                ++g_retraces;
                TG_INFO("gps line: the route changed (next point %.0f m off it), walked again (%d)", dist2d(f, g_ahead.front()),
                        g_retraces);
                retrace(me);
            } else if (g_offChecks >= 3 && dist2d(c, me) > kOnLine * 2) {
                // off the line for 3 s (a detour round an obstacle, a slip): the walk again from the line point nearest
                // Arthur, the old points ahead may lie behind an obstacle
                g_offChecks = 0;
                ++g_retraces;
                TG_INFO("gps line: Arthur %.0f m off the line, walked again from the nearest point (%d)", dist2d(c, me), g_retraces);
                retrace(me);
            }
        }
    }
    extend(me, 4);
    if (t >= g_nextLog) {
        g_nextLog = t + 5000;
        TG_INFO("gps line: %s", describe().c_str());
    }
}

bool nextPoint(const Vector3& me, Vector3& out) {
    if (!g_on) return false;
    // drop the points Arthur has reached, and a point when the one after it is already closer to him
    while (!g_ahead.empty() && dist2d(g_ahead.front(), me) < kReach) g_ahead.pop_front();
    while (g_ahead.size() > 1 && dist2d(g_ahead[1], me) < dist2d(g_ahead.front(), me) - 2.0f) g_ahead.pop_front();
    if (g_ahead.empty()) return false;
    out = g_ahead.front();
    return true;
}

bool onLine(const Vector3&) { return g_on && g_onLine; }

void pointsAhead(std::vector<Vector3>& out) {
    out.clear();
    if (g_on) out.assign(g_ahead.begin(), g_ahead.end());
}

bool done(const Vector3& me) { return g_on && g_complete && (g_ahead.empty() || (g_ahead.size() == 1 && dist2d(g_ahead.front(), me) < 25.0f)); }

bool lost() { return g_on && g_misses >= 3; }

std::string describe() {
    char buf[200];
    Vector3 me = pos(player());
    std::snprintf(buf, sizeof buf, "%zu points ahead (%.0f m), next %.0f m, on the line %d, end %s, walked %d, new routes %d",
                  g_ahead.size(), aheadLength(me), g_ahead.empty() ? -1.0f : dist2d(g_ahead.front(), me), int(g_onLine),
                  g_complete ? "reached" : "not yet", g_walked, g_retraces);
    return buf;
}

}  // namespace tg::gpsline
