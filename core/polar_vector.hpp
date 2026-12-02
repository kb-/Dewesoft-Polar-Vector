#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

namespace polar_vector {
struct PolarValue {
    double magnitude;
    std::optional<double> angle_degrees;
};

inline std::optional<PolarValue> to_polar(double real, double imaginary) {
    if (!std::isfinite(real) || !std::isfinite(imaginary)) return std::nullopt;
    const double magnitude = std::hypot(real, imaginary);
    if (!std::isfinite(magnitude)) return std::nullopt;
    if (magnitude == 0.0) return PolarValue{0.0, std::nullopt};
    const double pi = std::acos(-1.0);
    double degrees = std::atan2(imaginary, real) * (180.0 / pi);
    if (degrees < 0.0) degrees += 360.0;
    if (degrees >= 360.0 || degrees == 0.0) degrees = 0.0;
    return PolarValue{magnitude, degrees};
}

// Round upward to a readable 1/2/5 scale, with a finite extreme-value guard.
inline double nice_radius(double magnitude) {
    if (!std::isfinite(magnitude) || magnitude <= 0.0) return 1.0;
    const double decade = std::pow(10.0, std::floor(std::log10(magnitude)));
    if (decade == 0.0 || !std::isfinite(decade)) return magnitude;
    for (double multiplier : {1.0, 2.0, 5.0, 10.0}) {
        const double candidate = decade * multiplier;
        if (std::isfinite(candidate) && candidate >= magnitude) return candidate;
    }
    return magnitude;
}

class RadialScale {
public:
    double maximum() const { return maximum_; }
    bool automatic() const { return automatic_; }
    bool set_manual(double maximum) {
        if (!std::isfinite(maximum) || maximum <= 0.0) return false;
        maximum_ = maximum;
        automatic_ = false;
        return true;
    }
    void set_automatic() { automatic_ = true; initialized_ = false; }
    void reset() { initialized_ = false; if (automatic_) maximum_ = 1.0; }
    // Proposed hysteresis: expand immediately; shrink below 40% of range.
    void observe(double magnitude) {
        if (!automatic_ || !std::isfinite(magnitude) || magnitude <= 0.0) return;
        if (!initialized_ || magnitude > maximum_ || magnitude < 0.4 * maximum_) {
            maximum_ = nice_radius(magnitude);
            initialized_ = true;
        }
    }
private:
    double maximum_ = 1.0;
    bool automatic_ = true;
    bool initialized_ = false;
};

struct Endpoint { double x; double y; bool overrange; };
// Unit-circle coordinates: right is positive x; screen down is positive y.
inline std::optional<Endpoint> endpoint(const PolarValue& value, double maximum) {
    if (!std::isfinite(maximum) || maximum <= 0.0 ||
        !std::isfinite(value.magnitude) || value.magnitude < 0.0) return std::nullopt;
    if (value.magnitude == 0.0) return Endpoint{0.0, 0.0, false};
    if (!value.angle_degrees || !std::isfinite(*value.angle_degrees)) return std::nullopt;
    const double radians = *value.angle_degrees * (std::acos(-1.0) / 180.0);
    const bool overrange = value.magnitude > maximum;
    const double fraction = overrange ? 1.0 : value.magnitude / maximum;
    return Endpoint{fraction * std::cos(radians), -fraction * std::sin(radians), overrange};
}
} // namespace polar_vector
