#pragma once

#include "lane_network.h"
#include "road/road_layout.h"
#include "lane_connection_settings.h"

#include <optional>

namespace ts
{
    class LaneNetworkBuilder
    {
    public:
        static LaneNetwork build(
    const RoadLayout& layout,
    const LaneConnectionSettings& settings = {});

    private:
        static std::optional<Lane> buildLane(const RoadLayoutSegment& segment, LaneDirection direction, uint32_t laneIndex);
    };
}