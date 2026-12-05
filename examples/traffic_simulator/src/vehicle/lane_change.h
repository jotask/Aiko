#pragma once
#include "navigation/lane_sampler.h"
#include "navigation/traffic_route.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace ts
{
    // LaneNetworkBuilder samples all lanes of a road at the same road stations.
    // Arc lengths differ on curves; a shared numeric distance is not a station.
    struct LaneStationMap
    {
        std::vector<std::pair<float, float>> stations;
        float minScale = 1, maxScale = 1;
        float target(float source) const
        {
            if (stations.empty())
                return source;
            const auto i = std::upper_bound(stations.begin(), stations.end(), source, [](float d, const auto& p) { return d < p.first; });
            if (i == stations.begin())
                return i->second;
            if (i == stations.end())
                return stations.back().second;
            const auto& a = *(i - 1);
            const auto& b = *i;
            return a.second + (b.second - a.second) * std::clamp((source - a.first) / (b.first - a.first), 0.0f, 1.0f);
        }
        float scale(float source) const
        {
            if (stations.size() < 2)
                return 1;
            auto i = std::upper_bound(stations.begin(), stations.end(), source, [](float d, const auto& p) { return d < p.first; });
            if (i == stations.begin())
                ++i;
            if (i == stations.end())
                --i;
            return (i->second - (i - 1)->second) / (i->first - (i - 1)->first);
        }
        static std::optional<LaneStationMap> build(const Lane& from, const Lane& to)
        {
            if (from.id.segmentId != to.id.segmentId || from.id.direction != to.id.direction || from.startNodeId != to.startNodeId || from.endNodeId != to.endNodeId || from.samples.size() != to.samples.size() || from.samples.size() < 2 || from.length <= 0 || to.length <= 0)
                return std::nullopt;
            const auto a = from.id.index, b = to.id.index;
            if ((a > b ? a - b : b - a) != 1)
                return std::nullopt;
            LaneStationMap map;
            map.minScale = 2;
            map.maxScale = .5f;
            for (std::size_t i = 0; i < from.samples.size(); ++i)
            {
                const auto& x     = from.samples[i];
                const auto& y     = to.samples[i];
                const auto offset = y.position - x.position;
                const float along = offset.x * x.tangent.x + offset.y * x.tangent.y;
                const float width = std::hypot(offset.x, offset.y);
                const float dot   = x.tangent.x * y.tangent.x + x.tangent.y * y.tangent.y;
                if (!std::isfinite(width) || !std::isfinite(along) || !std::isfinite(dot) || !std::isfinite(x.distance) || !std::isfinite(y.distance) || dot < .98f || std::abs(along) > .15f || width < .5f || width > 1.5f * (from.width + to.width))
                    return std::nullopt;
                if (i)
                {
                    const float dx = x.distance - from.samples[i - 1].distance, dy = y.distance - to.samples[i - 1].distance;
                    if (dx <= 0 || dy <= 0)
                        return std::nullopt;
                    const float k = dy / dx;
                    // Exclude extreme offsets/tight curves until full swept
                    // body lane-change collision checks are available.
                    if (!std::isfinite(k) || k < .5f || k > 2)
                        return std::nullopt;
                    map.minScale = std::min(map.minScale, k);
                    map.maxScale = std::max(map.maxScale, k);
                }
                map.stations.emplace_back(x.distance, y.distance);
            }
            return map;
        }
    };
    struct LaneChange
    {
        TrafficRoute targetTrip;
        float startDistance = 0, length = 0;
        LaneStationMap stationMap;
        float targetDistance(float d) const
        {
            return stationMap.target(d);
        }
    };
    inline bool compatibleLaneChangeGeometry(const Lane& from, const Lane& to)
    {
        return LaneStationMap::build(from, to).has_value();
    }

    inline std::optional<LaneSample> sampleLaneChange(const Lane& from, const Lane& to, const LaneChange& change, float distance)
    {
        const auto a = LaneSampler::sample(from.samples, distance);
        const auto b = LaneSampler::sample(to.samples, change.targetDistance(distance));
        if (!a || !b || change.length <= 0)
            return std::nullopt;
        const float u     = std::clamp((distance - change.startDistance) / change.length, 0.0f, 1.0f);
        const float blend = u * u * (3 - 2 * u), derivative = 6 * u * (1 - u) / change.length;
        const auto tangent = a->tangent * (1 - blend) + b->tangent * (blend * change.stationMap.scale(distance)) + (b->position - a->position) * derivative;
        const float norm   = std::hypot(tangent.x, tangent.y);
        if (!std::isfinite(norm) || norm <= .00001f)
            return std::nullopt;
        return LaneSample{.position = a->position + (b->position - a->position) * blend, .tangent = tangent / norm, .distance = distance};
    }
}
