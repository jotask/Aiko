#pragma once

#include "lane.h"
#include "lane_connection.h"

#include <span>
#include <vector>

namespace ts
{
    class LaneNetwork
    {
    public:
        void clear();
        void clearConnections();

        bool addLane(Lane lane);
        bool addConnection(LaneConnection connection);

        const Lane* getLane(const LaneId& id) const;

        const LaneConnection* getConnection(
            const LaneConnectionId& id) const;

        std::span<const Lane> lanes() const
        {
            return m_lanes;
        }

        std::span<const LaneConnection> connections() const
        {
            return m_connections;
        }

    private:
        std::vector<Lane> m_lanes;
        std::vector<LaneConnection> m_connections;
    };
}