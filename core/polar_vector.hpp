#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace polar_vector {
struct PolarValue {
    double magnitude = 0;
    std::optional<double> angle_degrees;
};

inline std::optional<PolarValue> to_polar(double real, double imaginary) {
    if (!std::isfinite(real) || !std::isfinite(imaginary))
        return std::nullopt;
    const double magnitude = std::hypot(real, imaginary);
    if (!std::isfinite(magnitude))
        return std::nullopt;
    if (magnitude == 0.0)
        return PolarValue{0.0, std::nullopt};
    const double pi = std::acos(-1.0);
    double degrees = std::atan2(imaginary, real) * (180.0 / pi);
    if (degrees < 0.0)
        degrees += 360.0;
    if (degrees >= 360.0 || degrees == 0.0)
        degrees = 0.0;
    return PolarValue{magnitude, degrees};
}

// Round upward to a readable 1/2/5 scale, with a finite extreme-value guard.
inline double nice_radius(double magnitude) {
    if (!std::isfinite(magnitude) || magnitude <= 0.0)
        return 1.0;
    const double decade = std::pow(10.0, std::floor(std::log10(magnitude)));
    if (decade == 0.0 || !std::isfinite(decade))
        return magnitude;
    for (double multiplier : {1.0, 2.0, 5.0, 10.0}) {
        const double candidate = decade * multiplier;
        if (std::isfinite(candidate) && candidate >= magnitude)
            return candidate;
    }
    return magnitude;
}

class RadialScale {
  public:
    double maximum() const { return maximum_; }
    bool automatic() const { return automatic_; }
    bool set_manual(double radius) {
        if (!std::isfinite(radius) || radius <= 0.0)
            return false;
        maximum_ = radius;
        automatic_ = false;
        return true;
    }
    void set_automatic() {
        automatic_ = true;
        initialized_ = false;
    }
    void reset() {
        initialized_ = false;
        if (automatic_)
            maximum_ = 1.0;
    }
    // Proposed hysteresis: expand immediately; shrink below 40% of range.
    void observe(double magnitude) {
        if (!automatic_ || !std::isfinite(magnitude) || magnitude <= 0.0)
            return;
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

struct Endpoint {
    double x;
    double y;
    bool overrange;
};
// Unit-circle coordinates: right is positive x; screen down is positive y.
inline std::optional<Endpoint> endpoint(const PolarValue &value, double maximum) {
    if (!std::isfinite(maximum) || maximum <= 0.0 || !std::isfinite(value.magnitude) || value.magnitude < 0.0)
        return std::nullopt;
    if (value.magnitude == 0.0)
        return Endpoint{0.0, 0.0, false};
    if (!value.angle_degrees || !std::isfinite(*value.angle_degrees))
        return std::nullopt;
    const double radians = *value.angle_degrees * (std::acos(-1.0) / 180.0);
    const bool overrange = value.magnitude > maximum;
    const double fraction = overrange ? 1.0 : value.magnitude / maximum;
    return Endpoint{fraction * std::cos(radians), -fraction * std::sin(radians), overrange};
}

struct Point {
    double x;
    double y;
};

struct Arrow {
    std::array<Point, 4> shaft;
    std::array<Point, 3> head;
};

// Coordinates are offsets from the plot center, in canvas pixels.
inline std::optional<Arrow> arrow_geometry(const Endpoint &end, double radius, double thickness) {
    const Point tip{end.x * radius, end.y * radius};
    const double length = std::hypot(tip.x, tip.y);
    if (!(length >= 1.0) || !(thickness > 0) || !std::isfinite(thickness) || !std::isfinite(length) ||
        !std::isfinite(radius) || length > radius * (1 + 1e-12))
        return std::nullopt;
    const Point direction{tip.x / length, tip.y / length};
    const double headLength = (std::min)(4.0 * thickness, 0.75 * length);
    const double base = length - headLength;
    const double baseRatio = base / radius;
    const double rimClearance = radius * std::sqrt((std::max)(0.0, 1.0 - baseRatio * baseRatio));
    const double headWidth = (std::min)(0.55 * headLength, rimClearance);
    const double shaftWidth = (std::min)(thickness / 2.0, headWidth);
    const auto point = [direction](double along, double across) {
        return Point{along * direction.x - across * direction.y, along * direction.y + across * direction.x};
    };
    return Arrow{
        {point(0, -shaftWidth), point(base, -shaftWidth), point(base, shaftWidth), point(0, shaftWidth)},
        {tip, point(base, headWidth), point(base, -headWidth)}};
}

// Request preceding asynchronous samples in acquisition-clock ticks.
// Preserve a wider default window; clamp to the recording start.
inline std::int64_t async_region_start(std::int64_t first, std::int64_t cursor,
                                       std::int64_t defaultStart, double sampleRate,
                                       double expectedAsyncRate) {
    if (first > cursor || !std::isfinite(sampleRate) || sampleRate <= 0)
        return defaultStart;
    const double seconds = std::isfinite(expectedAsyncRate) && expectedAsyncRate > 0
                               ? (std::min)(60.0, 8.0 / expectedAsyncRate)
                               : 10.0;
    const long double ticks = std::ceil(static_cast<long double>(seconds) * sampleRate);
    // Compare before converting to an integer, including extreme rates.
    const long double available = static_cast<long double>(cursor) - first;
    if (ticks >= available || ticks >= static_cast<long double>((std::numeric_limits<std::int64_t>::max)()))
        return first;
    const auto extended = cursor - static_cast<std::int64_t>(ticks);
    return (std::max)(first, (std::min)(defaultStart, extended));
}

// Logical indexes run from the oldest resident sample to the newest.
class DirectBuffer {
  public:
    DirectBuffer(long count, long capacity, long next) : count_(count), capacity_(capacity), next_(next) {}

    bool valid() const { return count_ > 0 && count_ <= capacity_ && next_ >= 0 && next_ < capacity_; }

    long count() const { return count_; }
    long copy_start(long index) const { return count_ == capacity_ ? index - count_ : index; }
    long physical(long index) const {
        if (count_ != capacity_)
            return index;
        const long tail = capacity_ - next_;
        return index < tail ? next_ + index : index - tail;
    }
    std::optional<long> logical(long physicalIndex) const {
        if (physicalIndex < 0 || physicalIndex >= count_)
            return std::nullopt;
        if (count_ != capacity_)
            return physicalIndex;
        return physicalIndex >= next_ ? physicalIndex - next_ : capacity_ - next_ + physicalIndex;
    }
    std::optional<long> cursor_copy_start(long physicalIndex) const {
        if (!valid())
            return std::nullopt;
        const auto index = logical(physicalIndex);
        return index ? std::optional<long>(copy_start(*index)) : std::nullopt;
    }

  private:
    long count_;
    long capacity_;
    long next_;
};
} // namespace polar_vector
