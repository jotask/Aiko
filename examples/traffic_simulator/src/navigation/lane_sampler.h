#pragma once

#include "lane/lane_sample.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <span>

namespace ts
{
    class LaneSampler
    {
    public:
        static std::optional<LaneSample> sample(std::span<const LaneSample> samples, float distance)
        {
            if (samples.size() < 2 || !std::isfinite(distance))
                return std::nullopt;
            distance = std::clamp(distance, samples.front().distance, samples.back().distance);
            if (distance <= samples.front().distance)
                return samples.front();
            if (distance >= samples.back().distance)
                return samples.back();
            const auto upper     = std::lower_bound(samples.begin(), samples.end(), distance, [](const LaneSample& s, float d) { return s.distance < d; });
            const auto& a        = *(upper - 1);
            const auto& b        = *upper;
            const float interval = b.distance - a.distance;
            if (!(interval > 0.0f))
                return std::nullopt;
            const float t = (distance - a.distance) / interval;
            auto tangent  = a.tangent + (b.tangent - a.tangent) * t;
            float length  = std::hypot(tangent.x, tangent.y);
            if (!(length > 0.00001f))
            {
                tangent = b.position - a.position;
                length  = std::hypot(tangent.x, tangent.y);
            }
            if (!(length > 0.00001f) || !std::isfinite(length))
                return std::nullopt;
            return LaneSample{.position = a.position + (b.position - a.position) * t, .tangent = tangent / length, .distance = distance};
        }
    };
}
