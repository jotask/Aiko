#pragma once

#include "demand/traffic_endpoint.h"
#include "lane/lane_network.h"
#include "navigation/lane_sampler.h"
#include "road/road_network.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <span>

namespace ts
{
    // Exact equality intentionally errs on the side of cancelling a vehicle
    // rather than relocating it into an occupied or geometrically changed path.
    template<class Path>
    bool samePathGeometry(const Path* a, const Path* b)
    {
        if (!a || !b || a->length != b->length || a->samples.size() != b->samples.size())
            return false;
        for (std::size_t i = 0; i < a->samples.size(); ++i)
        {
            const auto& x = a->samples[i];
            const auto& y = b->samples[i];
            if (x.position.x != y.position.x || x.position.y != y.position.y || x.tangent.x != y.tangent.x || x.tangent.y != y.tangent.y || x.distance != y.distance)
                return false;
        }
        return true;
    }

    // Only search the explicitly identified split children, never unrelated
    // nearby roads. Preserve direction and lane index on both candidates.
    inline void remapEndpointAfterSplit(TrafficEndpoint& endpoint, const LaneNetwork& previous, const LaneNetwork& next, std::span<const RoadSplitResult> splits)
    {
        const auto* old = previous.getLane(endpoint.lane);
        if (!old || next.getLane(endpoint.lane))
            return;
        const auto pose = LaneSampler::sample(old->samples, endpoint.fraction * old->length);
        if (!pose)
            return;
        float best         = std::numeric_limits<float>::infinity();
        auto bestId        = endpoint.lane;
        float bestFraction = endpoint.fraction;
        for (const auto& split: splits)
        {
            if (split.originalId != endpoint.lane.segmentId)
                continue;
            for (const auto segment: {split.firstId, split.secondId})
            {
                auto id          = endpoint.lane;
                id.segmentId     = segment;
                const auto* lane = next.getLane(id);
                if (!lane || lane->length <= 0.0f)
                    continue;
                for (std::size_t i = 1; i < lane->samples.size(); ++i)
                {
                    const auto& a       = lane->samples[i - 1];
                    const auto& b       = lane->samples[i];
                    const auto d        = b.position - a.position;
                    const float length2 = d.x * d.x + d.y * d.y;
                    if (length2 <= 0.000001f)
                        continue;
                    const auto offset     = pose->position - a.position;
                    const float t         = std::clamp((offset.x * d.x + offset.y * d.y) / length2, 0.0f, 1.0f);
                    const auto error      = pose->position - (a.position + d * t);
                    const float distance2 = error.x * error.x + error.y * error.y;
                    if (distance2 >= best)
                        continue;
                    best         = distance2;
                    bestId       = id;
                    bestFraction = std::clamp((a.distance + (b.distance - a.distance) * t) / lane->length, 0.0f, 1.0f);
                }
            }
        }
        endpoint.lane     = bestId;
        endpoint.fraction = bestFraction;
    }
}
