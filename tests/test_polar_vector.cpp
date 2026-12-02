#include "polar_vector.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>

using namespace polar_vector;
void check(bool result) {
    if (!result) {
        std::cerr << "check failed\n";
        std::exit(1);
    }
}
void near(double actual, double expected) { check(std::abs(actual - expected) < 1e-10); }
int main() {
    for (const auto &pair : {PolarValue{1, 0}, PolarValue{1, 90}, PolarValue{1, 180}, PolarValue{1, 270}}) {
        const double radians = *pair.angle_degrees * std::acos(-1.0) / 180;
        const auto value = to_polar(std::cos(radians), std::sin(radians));
        check(value.has_value());
        near(value->magnitude, 1);
        near(*value->angle_degrees, *pair.angle_degrees);
    }
    const auto p = to_polar(3, 4);
    check(p.has_value());
    near(p->magnitude, 5);
    near(*p->angle_degrees, 53.13010235415598);
    const auto zero = to_polar(0, 0);
    check(zero && !zero->angle_degrees);
    near(zero->magnitude, 0);
    check(!to_polar(std::numeric_limits<double>::quiet_NaN(), 1));
    check(!to_polar(1, std::numeric_limits<double>::infinity()));
    check(!to_polar(std::numeric_limits<double>::max(), std::numeric_limits<double>::max()));
    const double smallest = std::numeric_limits<double>::denorm_min();
    const auto tiny = to_polar(smallest, 0);
    check(tiny && tiny->magnitude == smallest);
    near(*tiny->angle_degrees, 0);
    const double largest = std::numeric_limits<double>::max();
    const auto large = to_polar(largest, 0);
    check(large && large->magnitude == largest);
    RadialScale extremeScale;
    extremeScale.observe(largest);
    check(extremeScale.maximum() == largest);
    const auto extremeEndpoint = endpoint(*large, extremeScale.maximum());
    check(extremeEndpoint && !extremeEndpoint->overrange);
    const auto e = endpoint(*p, 10);
    check(e && !e->overrange);
    near(e->x, .3);
    near(e->y, -.4);
    const auto clipped = endpoint(*p, 2);
    check(clipped && clipped->overrange);
    near(clipped->x, .6);
    near(clipped->y, -.8);
    const auto arrow = arrow_geometry(*clipped, 100, 4);
    check(arrow.has_value());
    near(arrow->head[0].x, 60);
    near(arrow->head[0].y, -80);
    near((arrow->shaft[0].x + arrow->shaft[3].x) / 2, 0);
    near((arrow->shaft[0].y + arrow->shaft[3].y) / 2, 0);
    const auto shortArrow = arrow_geometry(Endpoint{.02, 0, false}, 100, 20);
    check(shortArrow.has_value());
    check(shortArrow->head[1].x > 0 && shortArrow->head[1].x < 2);
    const auto thickArrow = arrow_geometry(Endpoint{0, -1, true}, 4, 20);
    check(thickArrow.has_value());
    for (const auto &vertex : thickArrow->head)
        check(std::hypot(vertex.x, vertex.y) <= 4);
    for (const auto &vertex : thickArrow->shaft)
        check(std::hypot(vertex.x, vertex.y) <= 4);
    check(!arrow_geometry(Endpoint{0, 0, false}, 100, 4));
    check(!arrow_geometry(Endpoint{1, 0, false}, 100, std::numeric_limits<double>::infinity()));
    // Sparse asynchronous samples need a lookback independent of the acquisition block.
    check(async_region_start(0, 5000, 4900, 1000, 1) == 0);
    check(async_region_start(0, 20000, 19900, 1000, 1) == 12000);
    check(async_region_start(0, 20000, 19900, 1000, 1000) == 19900);
    check(async_region_start(0, 20000, 19900, 1000, 0) == 10000);
    check(async_region_start(0, 20000, 19900, 1000, std::numeric_limits<double>::quiet_NaN()) == 10000);
    check(async_region_start(0, 100000, 99900, 1000, .001) == 40000);
    check(async_region_start(-2000, 0, -100, 1000, 1) == -2000);
    // NOLINTBEGIN(cppcheck:syntax,knownConditionTrueFalse)
    check(async_region_start(0, 10, 5, 0, 1) == 5);
    check(async_region_start(10, 0, 5, 1000, 1) == 5);
    // NOLINTEND(cppcheck:syntax,knownConditionTrueFalse)
    check(async_region_start(0, 20000, 19900, std::numeric_limits<double>::max(), 1) == 0);
    const DirectBuffer empty(0, 4, 0);
    check(!empty.valid());
    const DirectBuffer filling(3, 5, 3);
    check(filling.valid() && filling.copy_start(2) == 2 && filling.physical(2) == 2);
    check(!filling.logical(3));
    const DirectBuffer wrapped(5, 5, 2);
    check(wrapped.valid() && wrapped.copy_start(4) == -1 && wrapped.physical(4) == 1);
    for (long i = 0; i < wrapped.count(); ++i)
        check(wrapped.logical(wrapped.physical(i)) == i);
    // The host chooses the cursor sample; buffer translation is identical for both timebases.
    check(!empty.cursor_copy_start(0));
    check(!DirectBuffer(6, 5, 0).cursor_copy_start(0));
    check(!DirectBuffer(5, 5, 5).cursor_copy_start(0));
    check(!filling.cursor_copy_start(-1));
    check(!filling.cursor_copy_start(3));
    check(filling.cursor_copy_start(0) == 0);
    check(filling.cursor_copy_start(2) == 2);
    check(wrapped.cursor_copy_start(2) == -5);
    check(wrapped.cursor_copy_start(1) == -1);
    check(!wrapped.cursor_copy_start(5));
    for (long capacity = 1; capacity <= 128; ++capacity) {
        for (long next = 0; next < capacity; ++next) {
            const DirectBuffer buffer(capacity, capacity, next);
            for (long i = 0; i < capacity; ++i)
                check(buffer.cursor_copy_start(buffer.physical(i)) == i - capacity);
        }
        for (long count = 1; count < capacity; ++count) {
            const DirectBuffer buffer(count, capacity, count);
            for (long i = 0; i < count; ++i)
                check(buffer.cursor_copy_start(i) == i);
            check(!buffer.cursor_copy_start(count));
        }
    }
    check(!endpoint(*p, 0));
    check(!endpoint(PolarValue{1, std::nullopt}, 10));
    RadialScale scale;
    check(scale.automatic());
    scale.observe(3);
    near(scale.maximum(), 5);
    scale.observe(2.5);
    near(scale.maximum(), 5);
    scale.observe(1);
    near(scale.maximum(), 1);
    scale.observe(0);
    near(scale.maximum(), 1);
    scale.observe(6);
    near(scale.maximum(), 10);
    check(!scale.set_manual(0));
    check(!scale.set_manual(-1));
    check(!scale.set_manual(std::numeric_limits<double>::infinity()));
    check(scale.set_manual(4));
    scale.observe(20);
    near(scale.maximum(), 4);
    scale.reset();
    near(scale.maximum(), 4);
    scale.set_automatic();
    scale.observe(.3);
    near(scale.maximum(), .5);
    scale.reset();
    near(scale.maximum(), 1);
    check(nice_radius(std::numeric_limits<double>::denorm_min()) >=
          std::numeric_limits<double>::denorm_min());
    check(std::isfinite(nice_radius(std::numeric_limits<double>::max())));
    std::cout << "PolarVector core checks passed\n";
}
