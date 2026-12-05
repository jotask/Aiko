#pragma once

#include "navigation/lane_sampler.h"
#include "navigation/traffic_route.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace ts
{
    struct LaneChange
    {
        TrafficRoute targetTrip;
        float startDistance = 0.0f;
        float length        = 0.0f;
    };

    // First milestone: only straight, parallel, same-direction lanes with
    // matching longitudinal coordinates. Curved-lane mapping is future work.
    inline bool compatibleLaneChangeGeometry(const Lane& from, const Lane& to)
    {
        if (from.id.segmentId != to.id.segmentId || from.id.direction != to.id.direction || from.startNodeId != to.startNodeId || from.endNodeId != to.endNodeId || from.samples.size() < 2 || to.samples.size() < 2 || std::abs(from.length - to.length) > 0.002f || from.length <= 0.0f || to.length <= 0.0f)
            return false;
        const auto i = from.id.index;
        const auto j = to.id.index;
        if ((i > j ? i - j : j - i) != 1)
            return false;
        const auto direction = from.samples.front().tangent;
        const auto offset    = to.samples.front().position - from.samples.front().position;
        if (std::abs(offset.x * direction.x + offset.y * direction.y) > 0.002f)
            return false;
        const auto straight = [&](const Lane& lane)
        {
            for (const auto& s: lane.samples)
            {
                const auto expected = lane.samples.front().position + direction * s.distance;
                const auto error    = s.position - expected;
                if (std::hypot(error.x, error.y) > 0.002f || std::hypot(s.tangent.x - direction.x, s.tangent.y - direction.y) > 0.002f)
                    return false;
            }
            return true;
        };
        return straight(from) && straight(to);
    }

    inline std::optional<LaneSample> sampleLaneChange(const Lane& from, const Lane& to, const LaneChange& change, float distance)
    {
        const auto a = LaneSampler::sample(from.samples, distance);
        const auto b = LaneSampler::sample(to.samples, distance);
        if (!a || !b || change.length <= 0.0f)
            return std::nullopt;
        const float u          = std::clamp((distance - change.startDistance) / change.length, 0.0f, 1.0f);
        const float blend      = u * u * (3.0f - 2.0f * u);
        const float derivative = 6.0f * u * (1.0f - u) / change.length;
        auto tangent           = a->tangent + (b->position - a->position) * derivative;
        const float norm       = std::hypot(tangent.x, tangent.y);
        if (norm <= 0.00001f)
            return std::nullopt;
        return LaneSample{.position = a->position + (b->position - a->position) * blend, .tangent = tangent / norm, .distance = distance};
    }
}
