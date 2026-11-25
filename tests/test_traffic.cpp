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
    std::printf(fails ? "%d FAILED\n" : "all traffic tests passed\n", fails);
    return fails ? 1 : 0;
}
