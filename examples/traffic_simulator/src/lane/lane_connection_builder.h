#pragma once

#include "lane_connection_settings.h"
#include "lane_network.h"
#include "road/road_layout.h"
#include "traffic/traffic_manager.h"

#include <optional>

namespace ts
{
    class LaneConnectionBuilder
    {
    public:
        static void build(LaneNetwork& network, const RoadLayout& layout, const LaneConnectionSettings& settings = {}, const TrafficManager& traffic = {});

        static std::optional<LaneConnection> buildManualConnection(const Lane& from, const Lane& to, const RoadJunctionGeometry& junction, const LaneConnectionSettings& settings);

    private:
        static float calculateTurnAngle(const Lane& from, const Lane& to);

        static LaneTurnType classifyTurn(float angle, const LaneConnectionSettings& settings);

        static bool isTurnAllowed(LaneTurnType type, const LaneConnectionSettings& settings);

        static bool shouldConnect(const Lane& from, const Lane& to, uint32_t incomingLaneCount, uint32_t outgoingLaneCount, LaneTurnType type);

        static std::optional<LaneConnection> buildConnection(const Lane& from, const Lane& to, const RoadJunctionGeometry& junction, LaneTurnType type, float angle, const LaneConnectionSettings& settings);
    };
}
