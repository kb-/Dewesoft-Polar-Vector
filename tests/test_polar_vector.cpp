#include "polar_vector.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace polar_vector;
void check(bool result) { if (!result) { std::cerr << "check failed\n"; std::exit(1); } }
void near(double actual, double expected) { check(std::abs(actual - expected) < 1e-10); }
int main() {
    for (const auto& pair : {PolarValue{1, 0}, PolarValue{1, 90}, PolarValue{1, 180}, PolarValue{1, 270}}) {
        const double radians = *pair.angle_degrees * std::acos(-1.0) / 180;
        const auto value = to_polar(std::cos(radians), std::sin(radians));
        check(value.has_value()); near(value->magnitude, 1); near(*value->angle_degrees, *pair.angle_degrees);
    }
    const auto p = to_polar(3, 4); check(p.has_value()); near(p->magnitude, 5); near(*p->angle_degrees, 53.13010235415598);
    const auto zero = to_polar(0, 0); check(zero && !zero->angle_degrees); near(zero->magnitude, 0);
    check(!to_polar(std::numeric_limits<double>::quiet_NaN(), 1));
    check(!to_polar(1, std::numeric_limits<double>::infinity()));
    check(!to_polar(std::numeric_limits<double>::max(), std::numeric_limits<double>::max()));
    const auto e = endpoint(*p, 10); check(e && !e->overrange); near(e->x, .3); near(e->y, -.4);
    const auto clipped = endpoint(*p, 2); check(clipped && clipped->overrange); near(clipped->x, .6); near(clipped->y, -.8);
    check(!endpoint(*p, 0)); check(!endpoint(PolarValue{1, std::nullopt}, 10));
    RadialScale scale; check(scale.automatic()); scale.observe(3); near(scale.maximum(), 5);
    scale.observe(2.5); near(scale.maximum(), 5); scale.observe(1); near(scale.maximum(), 1);
    scale.observe(0); near(scale.maximum(), 1); scale.observe(6); near(scale.maximum(), 10);
    check(!scale.set_manual(0)); check(!scale.set_manual(-1)); check(!scale.set_manual(std::numeric_limits<double>::infinity()));
    check(scale.set_manual(4)); scale.observe(20); near(scale.maximum(), 4); scale.reset(); near(scale.maximum(), 4);
    scale.set_automatic(); scale.observe(.3); near(scale.maximum(), .5); scale.reset(); near(scale.maximum(), 1);
    check(nice_radius(std::numeric_limits<double>::denorm_min()) >= std::numeric_limits<double>::denorm_min());
    check(std::isfinite(nice_radius(std::numeric_limits<double>::max())));
    std::cout << "PolarVector core checks passed\n";
}
