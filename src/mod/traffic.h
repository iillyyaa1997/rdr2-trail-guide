#pragma once
// Traffic avoidance for the autopilot, v3 (25.11 «слишком сильно тормозит на максимальной скорости, можно умнее»).
// v2 dropped to a trot or a walk and pulled RB for anyone in a wide corridor ahead - a man standing 2.5 m off the road
// cost the whole flat out. v3 predicts where each road user will be when we meet it (both velocities), keeps the pace
// when a swerve passes it with room to spare, and slows only as far as a swerve still needs; it brakes only when no
// pace leaves room. Pure maths, no game calls: tested on the host (tests/test_traffic.cpp).
#include <algorithm>
#include <cmath>
#include <vector>

namespace tg::traffic {

struct Body {
    float halfLen = 0.35f, halfWid = 0.35f;  // metres: half the length (along its facing) and half the width
};

// another road user in the path frame: x = metres ahead along the path's heading, y = metres to the right
struct Other {
    int id = 0;
    float x = 0, y = 0;    // where it is now, from our horse
    float vx = 0, vy = 0;  // its own velocity, in the path frame
    float hx = 1, hy = 0;  // its facing, a unit vector in the path frame
    Body body;
    float wander = 0.3f;   // m/s it may veer off its course before we meet (people and animals more, horses on the road less)
    bool crowd = true;     // counts toward a busy road (a wagon's team does not: the wagon counts)
};

// The path ahead as a polyline (x east, y north), our horse first: road users are placed along it - metres along the path
// and metres off it - so one on the road past a bend is still "ahead on our line" (25.11 window: a wagon round a bend
// showed up only 19 m out in the straight frame)
struct PathFrame {
    std::vector<float> xs, ys;
    std::vector<float> cum;  // metres along the path at each point

    void build() {
        cum.assign(xs.size(), 0.0f);
        for (size_t i = 1; i < xs.size(); ++i) cum[i] = cum[i - 1] + std::hypot(xs[i] - xs[i - 1], ys[i] - ys[i - 1]);
    }
    // where (px, py) sits: s metres along, d metres to the right of the path, (tx, ty) the path's direction there
    bool project(float px, float py, float& s, float& d, float& tx, float& ty) const {
        if (xs.size() < 2) return false;
        float best = 1e9f;
        bool found = false;
        size_t last = xs.size() - 2;
        for (size_t i = 0; i <= last; ++i) {
            float ax = xs[i], ay = ys[i], sx = xs[i + 1] - ax, sy = ys[i + 1] - ay;
            float L = std::hypot(sx, sy);
            if (L < 0.01f) continue;
            float ux = sx / L, uy = sy / L;
            float t = (px - ax) * ux + (py - ay) * uy;  // metres along this piece
            if (i > 0 && t < 0) t = 0;                  // the first piece reaches back behind us, the last one on past its end
            if (i < last && t > L) t = L;
            float cx = ax + ux * t, cy = ay + uy * t;
            float dist = std::hypot(px - cx, py - cy);
            if (dist < best) {
                best = dist;
                found = true;
                s = cum[i] + t;
                d = (px - ax) * uy - (py - ay) * ux;  // right of the direction (ux, uy) is (uy, -ux)
                tx = ux;
                ty = uy;
            }
        }
        return found;
    }
    // the point s metres along the path (past the end: on along the last piece), its direction there
    bool pointAt(float s, float& x, float& y, float& tx, float& ty) const {
        if (xs.size() < 2) return false;
        size_t i = 0;
        while (i + 2 < xs.size() && cum[i + 1] < s) ++i;
        float sx = xs[i + 1] - xs[i], sy = ys[i + 1] - ys[i];
        float L = std::hypot(sx, sy);
        if (L < 0.01f) return false;
        tx = sx / L;
        ty = sy / L;
        float t = s - cum[i];
        x = xs[i] + tx * t;
        y = ys[i] + ty * t;
        return true;
    }
};

struct Params {
    float horizon = 4.0f;       // seconds ahead that count
    float lag = 0.5f;           // seconds before a swerve starts to tell (the horse turns)
    float maxSteerDeg = 30.0f;  // the widest swerve off the path's heading
    float maxShift = 3.5f;      // metres off the path we may go to pass (25.11: 4.2 m off took the horse into the roadside fence)
    float margin0 = 0.5f, marginPerMs = 0.04f;  // the gap kept: 0.5 m plus 0.04 m per m/s of our speed
};

// one road user we would meet: the side offsets of our line that would hit it
struct Gap {
    int id = 0;
    bool crowd = true;
    float t = 0;           // seconds to the closest approach
    float lo = 0, hi = 0;  // a side offset of our line (metres, + right) inside (lo, hi) comes too close
    float coreLo = 0, coreHi = 0;  // inside these the bodies touch (the kept gap left out)
};

// where `o` is at its closest approach while we ride straight along the path at v m/s; false: not on our way
inline bool gapOf(const Other& o, float v, const Body& me, const Params& P, Gap& g) {
    float wx = o.vx - v, wy = o.vy;  // its motion relative to us
    float w2 = wx * wx + wy * wy;
    float t = w2 > 1e-3f ? -(o.x * wx + o.y * wy) / w2 : 0.0f;
    if (t <= 0.0f || t > P.horizon) return false;  // drawing apart, keeping level with us, or too far off in time
    float mx = o.x + wx * t, my = o.y + wy * t;
    float ax = std::fabs(o.hx), ay = std::fabs(o.hy);
    float eAlong = o.body.halfLen * ax + o.body.halfWid * ay, eSide = o.body.halfLen * ay + o.body.halfWid * ax;
    // the gap kept grows with our speed and with the time to meet (25.11 window: a man 21 m out drifted onto our line
    // after a 0.2 m swerve had looked enough)
    float margin = P.margin0 + P.marginPerMs * v + std::min(0.8f, o.wander * t);
    if (std::fabs(mx) > me.halfLen + eAlong + margin) return false;  // it crosses well ahead of or behind us
    float c = me.halfWid + eSide + margin;
    g.id = o.id;
    g.crowd = o.crowd;
    g.t = t;
    g.lo = my - c;
    g.hi = my + c;
    float core = me.halfWid + eSide + 0.3f;
    g.coreLo = my - core;
    g.coreHi = my + core;
    return true;
}

struct Plan {
    bool any = false;      // something on the path or on our line within the horizon: keep to `lane`
    int id = 0;            // the most urgent of them (the log)
    float t = 0;           // seconds to meet it
    float lane = 0;        // the lane to keep, metres right of the path, that passes everything clear
    float shift = 0;       // metres from our line now to that lane (+ right)
    float steerDeg = 0;    // heading off the path (+ right) that makes the shift in time
    bool fits = true;      // that swerve is within maxSteerDeg (else the widest swerve, and slow down)
    bool core = false;     // on our line now we would touch it, not just pass close (only then a hard slow-down)
    bool deadAhead = false;  // and nearly head-on: its middle within half a body of ours
    int crowd = 0;         // road users near the path within the horizon
};

// The lane to take: outside every gap, within maxShift of the path, the cheapest to get to from `base` (our offset now),
// and the side being kept (`prefer` +1/-1) costs 4 m less than switching (25.11 window: a group of walkers spread over
// the road flipped the lane left and right every few tenths of a second, and the crossing over itself brought the brake);
// a little cost for distance from the path keeps us near the road's middle. false: no clear lane within reach.
inline bool clearShift(const std::vector<Gap>& gaps, float maxShift, float& out, int prefer = 0, float base = 0.0f) {
    auto blocked = [&](float s) {
        for (const Gap& g : gaps)
            if (s > g.lo && s < g.hi) return true;
        return false;
    };
    std::vector<float> cand = {0.0f};
    for (const Gap& g : gaps) {
        cand.push_back(g.hi + 0.01f);
        cand.push_back(g.lo - 0.01f);
    }
    bool found = false;
    float best = 0, bestCost = 1e9f;
    for (float s : cand) {
        // the side being kept may go 0.7 m further: at the edge of reach the lane flickered in and out (a wagon, 25.11)
        float reach = maxShift + (prefer != 0 && (s > 0) == (prefer > 0) ? 0.7f : 0.0f);
        if (std::fabs(s) > reach || blocked(s)) continue;
        float cost = std::fabs(s - base) + 0.3f * std::fabs(s);
        if (prefer != 0 && std::fabs(s) > 0.3f && (s > 0) != (prefer > 0)) cost += 4.0f;
        if (prefer == 0 && std::fabs(s) > 0.3f && s < 0) cost += 0.05f;  // ties: to the right
        if (cost < bestCost) { bestCost = cost; best = s; found = true; }
    }
    out = best;
    return found;
}

// The plan in lanes beside the path (25.11 window: planned from our own line, the swerve was forgotten the moment it
// had worked - the lane snapped back and forth). `others` are placed relative to the path; `base` is our own offset
// from it. The lane holds while anything sits on the path ahead, and the horse goes back once it is passed.
inline Plan plan(const std::vector<Other>& others, float v, const Body& me, const Params& P, int prefer = 0, float base = 0,
                 float keep = 0) {
    Plan p;
    std::vector<Gap> gaps;
    for (const Other& o : others) {
        Other q = o;
        q.y -= base;  // the meeting is worked out from where we ride now
        Gap g;
        if (!gapOf(q, v, me, P, g)) continue;
        g.lo += base;  // back to the path's terms
        g.hi += base;
        g.coreLo += base;
        g.coreHi += base;
        gaps.push_back(g);
    }
    for (const Gap& g : gaps)
        if (g.crowd && g.lo < 3.0f && g.hi > -3.0f) ++p.crowd;
    float L = 0;
    bool room = clearShift(gaps, P.maxShift, L, prefer, base);
    auto inside = [](float x, float lo, float hi) { return x > lo && x < hi; };
    // what blocks our line now must be beaten in time; what only blocks the path keeps the lane we are in
    float tFirst = 1e9f, tPath = 1e9f;
    int idPath = 0;
    for (const Gap& g : gaps) {
        if (inside(base, g.lo, g.hi) && g.t < tFirst) { tFirst = g.t; p.id = g.id; }
        if (inside(0.0f, g.lo, g.hi) && g.t < tPath) { tPath = g.t; idPath = g.id; }
        if (inside(base, g.coreLo, g.coreHi)) {
            p.core = true;
            if (std::fabs((g.coreLo + g.coreHi) * 0.5f - base) < 0.6f) p.deadAhead = true;
        }
    }
    if (tFirst > 1e8f && tPath > 1e8f) return p;  // the path and our line are clear: back onto the path
    p.any = true;
    if (tFirst > 1e8f) {
        // our line is clear already, the path is not: hold the lane being kept while it stays clear (25.11 window: holding
        // wherever the horse had drifted to walked it out to 5 m off the path), else where we are, within reach
        p.id = idPath;
        p.t = tPath;
        bool keepClear = keep != 0.0f && std::fabs(keep) <= P.maxShift + 0.7f;
        for (const Gap& g : gaps)
            if (inside(keep, g.lo, g.hi)) keepClear = false;
        p.lane = keepClear ? keep : std::max(-P.maxShift - 0.7f, std::min(P.maxShift + 0.7f, base));
        p.shift = p.lane - base;
        return p;
    }
    p.t = tFirst;
    if (!room) {
        // no clear lane within reach: as far as we may go on the side being kept (else the nearer edge of the first one,
        // which is kept from then on), and slow down - a lane picked afresh each tick crossed back and forth (thrown, 25.11)
        if (prefer != 0) {
            L = prefer > 0 ? P.maxShift : -P.maxShift;
        } else {
            for (const Gap& g : gaps)
                if (g.id == p.id) L = (g.hi - base < base - g.lo) ? g.hi : g.lo;
        }
        p.lane = std::max(-P.maxShift, std::min(P.maxShift, L));
        p.shift = p.lane - base;
        p.steerDeg = p.shift >= 0 ? P.maxSteerDeg : -P.maxSteerDeg;
        p.fits = false;
        return p;
    }
    p.lane = L;
    p.shift = L - base;
    // each gap that blocks our line now: the sideways speed that leaves it in time
    float need = 0;  // sin of the swerve angle
    for (const Gap& g : gaps) {
        if (!inside(base, g.lo, g.hi)) continue;
        float d = p.shift > 0 ? g.hi - base : base - g.lo;  // metres to its edge on our side of the swerve
        float time = g.t - P.lag;
        float k = time > 0.05f && v > 0.5f ? d / (v * time) : 9.0f;
        need = std::max(need, k);
    }
    float maxSin = std::sin(P.maxSteerDeg * 0.0174533f);
    p.fits = need <= maxSin;
    float ang = std::asin(std::min(need * 1.15f, maxSin)) * 57.2957795f;  // a little more than just enough
    p.steerDeg = p.shift >= 0 ? ang : -ang;
    return p;
}

// the fastest gait that still passes everything: try the pace we ride at, then each slower gait (gaitV[i] = its speed);
// slowing does not always help - against an oncoming rider a slower horse moves sideways slower and the meeting comes
// almost as soon, so a gait counts only where its swerve fits. None fits: brake (the least harm).
struct Decision {
    Plan plan;          // at the chosen pace
    int cap = 3;        // the fastest gait allowed (3 = no cap)
    bool brake = false;
};

inline Decision decide(const std::vector<Other>& others, float v, int gait, const float gaitV[4], const Body& me,
                       const Params& P, int prefer = 0, float base = 0, float keep = 0) {
    Decision d;
    d.plan = plan(others, v, me, P, prefer, base, keep);
    if (!d.plan.any || d.plan.fits) return d;
    for (int g = std::min(gait, 3) - 1; g >= 1; --g) {
        if (gaitV[g] >= v) continue;
        Plan q = plan(others, gaitV[g], me, P, prefer, base, keep);
        if (!q.any || q.fits) {
            d.cap = g;
            d.plan.steerDeg = q.any ? q.steerDeg : d.plan.steerDeg;
            break;
        }
    }
    if (d.cap == 3) d.cap = 1;  // no pace fits: a trot and the widest swerve
    if (!d.plan.core) {
        // only the kept gap is short, the bodies would not touch: within a second nothing slows (a last-moment brake
        // for a rider passing 2.1 m off cost the pace for nothing, window 25.11), earlier one gait down at most
        if (d.plan.t < 1.0f) d.cap = 3;
        else d.cap = std::max(d.cap, std::min(gait, 3) - 1);
        return d;
    }
    // within half a second neither a slower gait nor the brake changes the meeting, they only cost the pace (25.11
    // window: a wagon passing alongside 2.1 m off pulled 8.4 m/s down to 2.4); only dead ahead the brake still softens it
    if (d.plan.t < 0.5f && !d.plan.deadAhead) {
        d.cap = 3;
        return d;
    }
    // the horse does not shed speed at once: down to a trot soon, or a gallop very soon, needs the brake
    d.brake = v > 6.0f && ((d.cap <= 1 && d.plan.t < 2.0f) || (d.cap == 2 && d.plan.t < 1.2f && v > gaitV[2] + 1.5f));
    return d;
}

}  // namespace tg::traffic
