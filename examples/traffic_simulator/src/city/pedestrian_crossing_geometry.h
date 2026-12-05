#pragma once
#include "lane/lane_network.h"
#include "road/road_layout.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace ts
{
    // Draw and animate on the same road cross-section. The stripes sit just
    // inside the trimmed junction mouth, on the protected side of the stop line.
    struct PedestrianCrossingPath
    {
        SegmentId segment;
        aiko::vec2 mouth, inward, across;
        float halfWidth;
        static constexpr float CurbInset = 0.45f;
        static constexpr float Depth     = 0.9f;

        aiko::vec2 point(float lateral, float depth) const
        {
            return mouth + across * lateral + inward * depth;
        }
        aiko::vec2 pedestrian(float progress, bool reverse, float offset = 0) const
        {
            const float p       = std::clamp(progress, 0.0f, 1.0f);
            const float extent  = halfWidth + CurbInset;
            const float lateral = (2.0f * (reverse ? 1.0f - p : p) - 1.0f) * extent;
            return point(lateral, Depth * .5f + std::clamp(offset, -.32f, .32f));
        }
    };

    inline std::vector<PedestrianCrossingPath> pedestrianCrossingPaths(NodeId node, const RoadLayout& layout, const LaneNetwork& network)
    {
        std::vector<PedestrianCrossingPath> paths;
        for (const auto& road: layout.segments)
        {
            const bool start = road.startId == node, end = road.endId == node;
            if (start == end || road.geometry.samples.size() < 2)
                continue;
            // A road arm must participate in a resolved vehicle movement.
            // Include outbound-only arms as well as incoming ones.
            if (std::none_of(network.connections().begin(), network.connections().end(), [&](const auto& link) { return link.nodeId == node && (link.id.from.segmentId == road.id || link.id.to.segmentId == road.id); }))
                continue;
            const auto& sample = start ? road.geometry.samples.front() : road.geometry.samples.back();
            const auto p       = sample.position;
            const auto t       = sample.tangent * (start ? -1.0f : 1.0f);
            const float n = std::hypot(t.x, t.y), width = road.geometry.width;
            if (!std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(n) || n < .0001f || !std::isfinite(width) || width <= 0.0f)
                continue;
            const aiko::vec2 inward = t * (1.0f / n);
            paths.push_back({road.id, p, inward, {-inward.y, inward.x}, width * .5f});
        }
        // Stable batch-to-arm mapping regardless of layout iteration order.
        std::sort(paths.begin(), paths.end(), [](const auto& a, const auto& b) { return a.segment < b.segment; });
        return paths;
    }
}
