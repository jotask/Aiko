#pragma once

#include "traffic_types.h"

#include <span>
#include <vector>

namespace ts
{
    class RoadNetwork;

    class TrafficManager
    {
    public:
        void clear();

        bool setConnectionRule(NodeId nodeId, const LaneConnectionId& id, ConnectionRule rule);

        [[nodiscard]] ConnectionRule connectionRule(NodeId nodeId, const LaneConnectionId& id) const;

        void resetLane(NodeId nodeId, const LaneId& from);

        void resetJunction(NodeId nodeId);

        void pruneInvalidOverrides(const RoadNetwork& network);

        [[nodiscard]]
        std::span<const LaneConnectionOverride> overrides() const
        {
            return m_overrides;
        }

    private:
        std::vector<LaneConnectionOverride> m_overrides;
    };
}
