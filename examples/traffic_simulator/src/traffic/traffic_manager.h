#pragma once

#include "traffic_types.h"

#include <span>
#include <vector>

namespace ts
{
    class RoadNetwork;
    struct RoadSplitResult;

    class TrafficManager
    {
    public:
        void clear();

        const JunctionConnections* getJunction(NodeId nodeId) const;

        bool initializeJunction(NodeId nodeId, std::span<const LaneConnection> generatedConnections);

        bool addConnection(NodeId nodeId, const LaneConnectionId& id);

        bool removeConnection(NodeId nodeId, const LaneConnectionId& id);

        bool hasConnection(NodeId nodeId, const LaneConnectionId& id) const;

        bool clearJunction(NodeId nodeId);

        void regenerateJunction(NodeId nodeId);

        void pruneInvalidConnections(const RoadNetwork& network);
        void remapSplitSegment(const RoadSplitResult& split);

        std::span<const JunctionConnections> junctions() const
        {
            return m_junctions;
        }

    private:
        JunctionConnections* findJunction(NodeId nodeId);

        std::vector<JunctionConnections> m_junctions;
    };
}
