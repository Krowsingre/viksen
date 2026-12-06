#pragma once

#include <algorithm>
#include <cmath>
#include <string_view>

namespace atmos::core {

enum class MotionRole { Anchor, Reply, Pad, Strings, Texture };

// Deliberately conservative: known musical roles only, never infer 3D from stereo.
// Every song must also opt in. Unrecognized stems retain their existing placement.
inline MotionRole spatialMotionRole(std::string_view stem) {
    if (stem == "backing-vocals") return MotionRole::Reply;
    if (stem == "synth" || stem == "keyboard") return MotionRole::Pad;
    if (stem == "strings" || stem == "woodwinds") return MotionRole::Strings;
    if (stem == "fx") return MotionRole::Texture;
    return MotionRole::Anchor;
}

struct MotionPose {
    float azimuth, elevation, distance, width;
};

inline float spatialPhraseWindow(double now, double from, double to) {
    // Space follows the section's rise and resolves softly near its two ends.
    // An active sustained stem remains partly open through a section handoff.
    if (to <= from) return 1.0f;
    const double p = std::clamp((now - from) / (to - from), 0.0, 1.0);
    return static_cast<float>(0.65 + 0.35 * std::sin(3.141592653589793 * p));
}

inline float spatialMotionTarget(MotionRole role, float rms, float leadRms, float phrase) {
    if (role == MotionRole::Anchor || !std::isfinite(rms) || rms <= 0) return 0.0f;
    const float floor = role == MotionRole::Strings ? -62.0f : -55.0f;
    const float db = 20.0f * std::log10(rms);
    const float energy = std::clamp((db - floor) / 29.0f, 0.0f, 1.0f);
    // The backing harmonies widen more in the spaces left by the lead.
    const float answer = role == MotionRole::Reply
        ? 1.0f - 0.72f * std::clamp((leadRms - 0.009f) / 0.05f, 0.0f, 1.0f)
        : 1.0f;
    return energy * answer * std::clamp(phrase, 0.0f, 1.0f);
}

inline float easeSpatialMotion(float amount, float target, double dt, bool enabled) {
    if (!enabled) target = 0.0f;
    // Reject isolated transients and release more slowly than a phrase swells.
    const double tau = !enabled ? 0.34 : target > amount ? 1.15 : 2.45;
    const auto next = static_cast<float>(amount + (target - amount) * -std::expm1(-std::clamp(dt, 0.0, 0.5) / tau));
    return !enabled && next < 0.0005f ? 0.0f : next;
}

inline MotionPose moveSpatialPose(MotionPose base, MotionRole role, float amount) {
    if (role == MotionRole::Anchor || amount <= 0.0f) return base;
    const float direction = base.azimuth < 0 ? -1.0f : 1.0f;
    float turn = 0.0f, lift = 0.0f, widen = 0.0f;
    switch (role) {
        case MotionRole::Reply: lift = 4.0f; widen = 24.0f; break;
        case MotionRole::Pad: turn = 12.0f; lift = 5.0f; widen = 16.0f; break;
        case MotionRole::Strings: turn = 3.0f; lift = 4.0f; widen = 14.0f; break;
        case MotionRole::Texture: turn = 9.0f; lift = 2.0f; widen = 10.0f; break;
        case MotionRole::Anchor: break;
    }
    return {std::remainder(base.azimuth + direction * turn * amount, 360.0f),
            std::clamp(base.elevation + lift * amount, -90.0f, 90.0f),
            base.distance, std::clamp(base.width + widen * amount, 0.0f, 180.0f)};
}

} // namespace atmos::core
