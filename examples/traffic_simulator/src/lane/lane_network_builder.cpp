#include "lane_network_builder.h"

#include "lane_connection_builder.h"

#include <math/math.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace ts
{
    namespace
    {
        constexpr float MinSampleDistance = 0.000001f;

        double orientation(aiko::vec2 a, aiko::vec2 b, aiko::vec2 c)
        {
            const double ux = double(b.x) - a.x, uy = double(b.y) - a.y;
            const double vx = double(c.x) - a.x, vy = double(c.y) - a.y;
            return ux * vy - uy * vx;
        }

        bool intersects(aiko::vec2 a, aiko::vec2 b, aiko::vec2 c, aiko::vec2 d)
        {
            if (std::max(a.x, b.x) < std::min(c.x, d.x) || std::max(c.x, d.x) < std::min(a.x, b.x) || std::max(a.y, b.y) < std::min(c.y, d.y) || std::max(c.y, d.y) < std::min(a.y, b.y))
                return false;
            const double x = orientation(a, b, c), y = orientation(a, b, d);
            const double z = orientation(c, d, a), w = orientation(c, d, b);
            const auto oppositeOrZero = [](double p, double q) { return (p <= 0.0 && q >= 0.0) || (p >= 0.0 && q <= 0.0); };
            return oppositeOrZero(x, y) && oppositeOrZero(z, w);
        }
    }

    LaneNetwork LaneNetworkBuilder::build(const RoadLayout& layout, const LaneConnectionSettings& settings, TrafficManager& traffic)
    {
        LaneNetwork network;

        for (const RoadLayoutSegment& segment: layout.segments)
        {
            for (uint32_t i = 0; i < segment.profile.forwardLaneCount; ++i)
            {
                auto lane = buildLane(segment, LaneDirection::Forward, i);

                if (lane.has_value())
                {
                    network.addLane(std::move(*lane));
                }
            }

            for (uint32_t i = 0; i < segment.profile.backwardLaneCount; ++i)
            {
                auto lane = buildLane(segment, LaneDirection::Backward, i);

                if (lane.has_value())
                {
                    network.addLane(std::move(*lane));
                }
            }
        }

        LaneConnectionBuilder::build(network, layout, settings, traffic);
        return network;
    }

    std::optional<Lane> LaneNetworkBuilder::buildLane(const RoadLayoutSegment& segment, LaneDirection direction, uint32_t laneIndex)
    {
        const auto& samples        = segment.geometry.samples;
        const RoadProfile& profile = segment.profile;

        if (samples.size() < 2 || !profile.isValid())
        {
            return std::nullopt;
        }

        const bool backward = direction == LaneDirection::Backward;

        const uint32_t laneCount = backward ? profile.backwardLaneCount : profile.forwardLaneCount;

        if (laneIndex >= laneCount)
        {
            return std::nullopt;
        }

        const uint32_t physicalIndex = backward ? profile.backwardLaneCount - 1 - laneIndex : profile.backwardLaneCount + laneIndex;

        const float leftOffset = segment.geometry.width * 0.5f - profile.shoulderWidth;

        const float offset = leftOffset - (static_cast<float>(physicalIndex) + 0.5f) * profile.laneWidth;

        Lane lane;

        lane.id = {.segmentId = segment.id, .direction = direction, .index = laneIndex};

        lane.startNodeId = backward ? segment.endId : segment.startId;

        lane.endNodeId = backward ? segment.startId : segment.endId;

        lane.width      = profile.laneWidth;
        lane.speedLimit = profile.speedLimitKmh / 3.6f;

        lane.samples.reserve(samples.size());

        float accumulatedDistance = 0.0f;

        for (size_t i = 0; i < samples.size(); ++i)
        {
            const size_t sampleIndex = backward ? samples.size() - 1 - i : i;

            const RoadSample& roadSample = samples[sampleIndex];

            const aiko::vec2 position = roadSample.position + roadSample.normal * offset;

            const aiko::vec2 tangent = roadSample.tangent * (backward ? -1.0f : 1.0f);

            if (!aiko::math::isfinite(position) || !aiko::math::isfinite(tangent))
            {
                return std::nullopt;
            }

            if (!lane.samples.empty())
            {
                const auto step = position - lane.samples.back().position;
                if (aiko::math::dot(step, tangent) <= 0.0f || aiko::math::dot(step, lane.samples.back().tangent) <= 0.0f)
                    return std::nullopt;
                // Non-adjacent intersections indicate a self-crossing lane.
                for (std::size_t j = 1; j + 1 < lane.samples.size(); ++j)
                    if (intersects(lane.samples[j - 1].position, lane.samples[j].position, lane.samples.back().position, position))
                        return std::nullopt;
                const float distance = aiko::math::length(step);

                if (!std::isfinite(distance) || distance <= MinSampleDistance)
                {
                    return std::nullopt;
                }

                const float nextDistance = accumulatedDistance + distance;

                if (!std::isfinite(nextDistance) || nextDistance <= accumulatedDistance)
                {
                    return std::nullopt;
                }

                accumulatedDistance = nextDistance;
            }

            lane.samples.push_back({.position = position, .tangent = tangent, .distance = accumulatedDistance});
        }

        lane.length = accumulatedDistance;

        if (lane.length <= MinSampleDistance)
        {
            return std::nullopt;
        }

        return lane;
    }
}
