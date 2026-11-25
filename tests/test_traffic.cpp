// host tests for src/mod/traffic.h: c++ -std=c++17 -I src tests/test_traffic.cpp -o /tmp/tt && /tmp/tt
#include <cstdio>
#include <cstdlib>

#include "mod/traffic.h"

using namespace tg::traffic;

static int fails = 0;
#define CHECK(c)                                                    \
    do {                                                            \
        if (!(c)) {                                                 \
            std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #c); \
            ++fails;                                                \
        }                                                           \
    } while (0)

static const Body kHorse{1.3f, 0.5f};
static const Body kRider{1.2f, 0.45f};
static const Body kMan{0.35f, 0.35f};
static const Body kWagon{3.0f, 1.3f};
static const float kGaits[4] = {1.6f, 4.5f, 9.0f, 13.0f};

static Other at(float x, float y, float vx, float vy, Body b, int id = 1) {
    Other o;
    o.id = id;
    o.x = x;
    o.y = y;
    o.vx = vx;
    o.vy = vy;
    float n = std::sqrt(vx * vx + vy * vy);
    if (n > 0.1f) { o.hx = vx / n; o.hy = vy / n; }
    o.body = b;
    return o;
}

int main() {
    Params P;
    // a man standing 2.5 m off our line, 30 m ahead, flat out: v2 dropped to a trot; v3 keeps the pace
    {
        auto d = decide({at(30, 2.5f, 0, 0, kMan)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.cap == 3);
        CHECK(!d.brake);
        CHECK(std::fabs(d.plan.steerDeg) < 15.0f);
    }
    // a man 4 m off the line: not on our way at all
    {
        auto p = plan({at(30, 4.0f, 0, 0, kMan)}, 13.0f, kHorse, P);
        CHECK(!p.any);
    }
    // an oncoming rider dead ahead, seen 60 m out: a small early swerve, full pace
    {
        auto d = decide({at(60, 0.0f, -6, 0, kRider)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(d.cap == 3);
        CHECK(!d.brake);
        CHECK(std::fabs(d.plan.steerDeg) > 0.5f && std::fabs(d.plan.steerDeg) < 12.0f);
        CHECK(d.plan.steerDeg > 0);  // ties go to the right
    }
    // the same rider only 13 m out (the 25.11 throw): no swerve fits at any pace - brake
    {
        auto d = decide({at(13, 0.0f, -6, 0, kRider)}, 12.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(d.brake);
        CHECK(d.cap == 1);
    }
    // an oncoming rider 1 m to our left, 40 m out: swerve right, keep the pace
    {
        auto d = decide({at(40, -1.0f, -8, 0, kRider)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(d.plan.shift > 0);
        CHECK(d.plan.steerDeg > 0);
        CHECK(d.cap == 3);
    }
    // a rider ahead going our way slower (we overtake): passes by a swerve
    {
        auto d = decide({at(20, 0.5f, 7, 0, kRider)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(d.cap == 3);
        CHECK(d.plan.shift < 0);  // it is a little to the right: pass it on the left
    }
    // a rider ahead going our way as fast: never met
    {
        auto p = plan({at(20, 0.0f, 13, 0, kRider)}, 13.0f, kHorse, P);
        CHECK(!p.any);
    }
    // something behind us: ignored
    {
        auto p = plan({at(-10, 0.0f, 0, 0, kWagon)}, 13.0f, kHorse, P);
        CHECK(!p.any);
    }
    // a man crossing the road well ahead of us: he is gone before we get there
    {
        auto p = plan({at(40, -3.0f, 0, 3.0f, kMan)}, 9.0f, kHorse, P);  // reaches our line in 1 s, we arrive in 4.4 s
        CHECK(!p.any);
    }
    // a man stepping onto the road just as we arrive: on our way
    {
        auto p = plan({at(26, -4.0f, 0, 2.0f, kMan)}, 13.0f, kHorse, P);  // on our line in 2 s, we arrive in 2 s
        CHECK(p.any);
    }
    // a wagon parked across the whole road and men on both sides: no clear line within 6 m
    {
        std::vector<Other> wall = {at(20, 0, 0, 0, Body{3.0f, 1.3f}), at(20, -4.5f, 0, 0, kMan, 2), at(20, 4.5f, 0, 0, kMan, 3)};
        wall[0].hx = 0;
        wall[0].hy = 1;  // across the road
        auto d = decide(wall, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(!d.plan.fits || d.cap < 3);
    }
    // a parked wagon by the road edge 2 m to the right, seen early: a swerve, full pace
    {
        auto d = decide({at(50, 2.0f, 0, 0, kWagon)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(d.plan.steerDeg < 0);
        CHECK(d.cap == 3);
    }
    // a man in the middle 18 m ahead at full pace: a swerve no longer fits at 13 but does at a gallop
    {
        auto d = decide({at(18, 0.0f, 0, 0, kMan)}, 13.0f, 3, kGaits, kHorse, P);
        CHECK(d.plan.any);
        CHECK(!d.brake);
        std::printf("  man 18 m ahead at 13 m/s: cap %d, steer %.1f deg, fits %d\n", d.cap, d.plan.steerDeg, int(d.plan.fits));
    }
    // two oncoming riders side by side on the left half: pass both on the right
    {
        auto p = plan({at(50, -0.5f, -7, 0, kRider, 1), at(52, -2.5f, -7, 0, kRider, 2)}, 13.0f, kHorse, P);
        CHECK(p.any);
        CHECK(p.shift > 0);
    }
    // crowd: three people near our line
    {
        auto p = plan({at(20, 0.5f, 0, 0, kMan, 1), at(30, -1.0f, 0, 0, kMan, 2), at(35, 1.5f, 0, 0, kMan, 3)}, 9.0f, kHorse, P);
        CHECK(p.crowd == 3);
    }
    // the path frame: a road going north 30 m, then bending east; a wagon on the road 20 m past the bend
    {
        PathFrame f;
        f.xs = {0, 0, 10, 30};
        f.ys = {0, 30, 40, 42};
        f.build();
        float s, d, tx, ty;
        CHECK(f.project(28.0f, 42.5f, s, d, tx, ty));  // on the road past the bend, a little to its left
        CHECK(s > 58.0f && s < 66.0f);  // 30 + 14.1 + 18
        CHECK(d < 0.0f && d > -1.5f);
        CHECK(tx > 0.9f);
        CHECK(f.project(3.0f, 10.0f, s, d, tx, ty));  // 3 m east of the first straight: to the right
        CHECK(std::fabs(s - 10.0f) < 0.01f && std::fabs(d - 3.0f) < 0.01f);
        CHECK(f.project(0.5f, -5.0f, s, d, tx, ty));  // behind us
        CHECK(s < 0.0f);
        CHECK(f.project(30.0f, 60.0f, s, d, tx, ty));  // past the end, beside the last piece's extension
        CHECK(s > 40.0f);
        float x, y;
        CHECK(f.pointAt(10.0f, x, y, tx, ty));
        CHECK(std::fabs(x) < 0.01f && std::fabs(y - 10.0f) < 0.01f && ty > 0.99f);
        CHECK(f.pointAt(37.07f, x, y, tx, ty));  // half way along the bend piece
        CHECK(std::fabs(x - 5.0f) < 0.05f && std::fabs(y - 35.0f) < 0.05f);
        CHECK(f.pointAt(100.0f, x, y, tx, ty));  // past the end
        CHECK(x > 30.0f);
    }
    // two walkers side by side across our line: the side once taken is kept
    {
        std::vector<Other> two = {at(20, 0.4f, 0, 0, kMan, 1), at(20, -0.6f, 0, 0, kMan, 2)};
        auto free = plan(two, 9.0f, kHorse, P);
        auto keepLeft = plan(two, 9.0f, kHorse, P, -1);
        auto keepRight = plan(two, 9.0f, kHorse, P, +1);
        CHECK(free.any);
        CHECK(keepLeft.shift < 0);
        CHECK(keepRight.shift > 0);
    }
    // a walker's margin grows with the time to meet
    {
        Gap g1, g2;
        Other o = at(40, 0, 0, 0, kMan);
        o.wander = 0.4f;
        CHECK(gapOf(o, 13.0f, kHorse, P, g1));
        o.x = 13;
        CHECK(gapOf(o, 13.0f, kHorse, P, g2));
        CHECK((g1.hi - g1.lo) > (g2.hi - g2.lo) + 0.5f);
    }
    // a rider passing 2.1 m off, 0.4 s away: the kept gap is short but nobody touches - no brake, no slow-down
    {
        auto d = decide({at(6, 2.1f, -6, 0, kRider)}, 12.0f, 3, kGaits, kHorse, P);
        CHECK(!d.brake);
        CHECK(d.cap == 3);
    }
    // a wagon alongside, 0.3 s away, 2.1 m off its middle: no brake
    {
        auto d = decide({at(3, -2.1f, -5, 0, kWagon)}, 8.4f, 3, kGaits, kHorse, P);
        CHECK(!d.brake);
        CHECK(d.cap == 3);
    }
    // a wagon's team does not make a crowd
    {
        std::vector<Other> team = {at(30, -1, -5, 0, kWagon, 1), at(34, -1.5f, -5, 0, kRider, 2), at(34, -0.5f, -5, 0, kRider, 3)};
        team[1].crowd = team[2].crowd = false;
        auto p = plan(team, 12.0f, kHorse, P);
        CHECK(p.crowd == 1);
    }
    // already in a clear lane 2.5 m right of the path, a rider coming down the path: hold the lane (not back to 0)
    {
        auto p = plan({at(40, 0.0f, -6, 0, kRider)}, 12.0f, kHorse, P, +1, 2.5f);
        CHECK(p.any);
        CHECK(std::fabs(p.lane - 2.5f) < 0.6f);
        CHECK(p.fits);
    }
    // the rider has passed: back onto the path
    {
        auto p = plan({at(-5, 0.0f, -6, 0, kRider)}, 12.0f, kHorse, P, +1, 2.5f);
        CHECK(!p.any);
    }
    // drifted 5 m off while keeping a 2.7 m lane: the kept lane holds, not the drift
    {
        auto p = plan({at(30, 0.0f, -6, 0, kRider)}, 12.0f, kHorse, P, -1, -4.9f, -2.7f);
        CHECK(p.any);
        CHECK(std::fabs(p.lane + 2.7f) < 0.01f);
    }
    // a group of walkers over the middle, the left lane being kept: it stays left though we are still right of them
    {
        std::vector<Other> grp = {at(40, -0.3f, 1, 0, kMan, 1), at(42, 0.2f, 1, 0, kMan, 2), at(45, 1.3f, 1, 0, kMan, 3)};
        auto p = plan(grp, 12.0f, kHorse, P, -1, 1.7f, -2.8f);
        CHECK(p.any);
        CHECK(p.lane < 0);
    }
    // an oncoming wagon and its team over the middle: the kept right side holds tick after tick, whatever the reach
    {
        std::vector<Other> w = {at(40, 0.0f, -5, 0, Body{3.0f, 1.2f}, 1), at(44, -0.8f, -5, 0, kRider, 2), at(44, 0.8f, -5, 0, kRider, 3)};
        w[1].crowd = w[2].crowd = false;
        for (float base : {0.0f, 0.5f, 1.5f, 2.5f}) {
            auto p = plan(w, 12.0f, kHorse, P, +1, base, 3.0f);
            CHECK(p.any);
            CHECK(p.lane > 0);
        }
    }
    std::printf(fails ? "%d FAILED\n" : "all traffic tests passed\n", fails);
    return fails ? 1 : 0;
}
