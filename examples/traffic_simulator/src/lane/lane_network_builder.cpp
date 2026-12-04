#include "lane_network_builder.h"

#include "lane_connection_builder.h"

#include <cmath>
#include <utility>

namespace ts
{
    namespace
    {
        constexpr float MinSampleDistance = 0.000001f;
    }

    LaneNetwork LaneNetworkBuilder::build(
        const RoadLayout& layout,
        const LaneConnectionSettings& settings)
    {
        LaneNetwork network;

        for (const RoadLayoutSegment& segment : layout.segments)
        {
            for (uint32_t i = 0;
                 i < segment.profile.forwardLaneCount;
                 ++i)
            {
                auto lane = buildLane(
                    segment,
                    LaneDirection::Forward,
                    i);

                if (lane.has_value())
                {
                    network.addLane(std::move(*lane));
                }
            }

            for (uint32_t i = 0;
                 i < segment.profile.backwardLaneCount;
                 ++i)
            {
                auto lane = buildLane(
                    segment,
                    LaneDirection::Backward,
                    i);

                if (lane.has_value())
                {
                    network.addLane(std::move(*lane));
                }
            }
        }

        LaneConnectionBuilder::build(network, layout, settings);

        return network;
    }

    std::optional<Lane> LaneNetworkBuilder::buildLane(
        const RoadLayoutSegment& segment,
        LaneDirection direction,
        uint32_t laneIndex)
    {
        const auto& samples = segment.geometry.samples;
        const RoadProfile& profile = segment.profile;

        if (samples.size() < 2 || !profile.isValid())
        {
            return std::nullopt;
        }

        const bool backward =
            direction == LaneDirection::Backward;

        const uint32_t laneCount = backward
            ? profile.backwardLaneCount
            : profile.forwardLaneCount;

        if (laneIndex >= laneCount)
        {
            return std::nullopt;
        }

        const uint32_t physicalIndex = backward
            ? profile.backwardLaneCount - 1 - laneIndex
            : profile.backwardLaneCount + laneIndex;

        const float leftOffset =
            segment.geometry.width * 0.5f -
            profile.shoulderWidth;

        const float offset =
            leftOffset -
            (static_cast<float>(physicalIndex) + 0.5f) *
            profile.laneWidth;

        Lane lane;

        lane.id = {
            .segmentId = segment.id,
            .direction = direction,
            .index = laneIndex
        };

        lane.startNodeId = backward
            ? segment.endId
            : segment.startId;

        lane.endNodeId = backward
            ? segment.startId
            : segment.endId;

        lane.width = profile.laneWidth;

        lane.samples.reserve(samples.size());

        float accumulatedDistance = 0.0f;

        for (size_t i = 0; i < samples.size(); ++i)
        {
            const size_t sampleIndex = backward
                ? samples.size() - 1 - i
                : i;

            const RoadSample& roadSample =
                samples[sampleIndex];

            const aiko::vec2 position =
                roadSample.position +
                roadSample.normal * offset;

            const aiko::vec2 tangent =
                roadSample.tangent *
                (backward ? -1.0f : 1.0f);

            if (!aiko::math::isfinite(position) ||
                !aiko::math::isfinite(tangent))
            {
                return std::nullopt;
            }

            if (!lane.samples.empty())
            {
                const float distance = aiko::math::length(
                    position - lane.samples.back().position);

                if (!std::isfinite(distance) ||
                    distance <= MinSampleDistance)
                {
                    return std::nullopt;
                }

                const float nextDistance =
                    accumulatedDistance + distance;

                if (!std::isfinite(nextDistance) ||
                    nextDistance <= accumulatedDistance)
                {
                    return std::nullopt;
                }

                accumulatedDistance = nextDistance;
            }

            lane.samples.push_back({
                .position = position,
                .tangent = tangent,
                .distance = accumulatedDistance
            });
        }

        lane.length = accumulatedDistance;

        if (lane.length <= MinSampleDistance)
        {
            return std::nullopt;
        }

        return lane;
    }
}