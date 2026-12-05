#pragma once

#include "traffic_types.h"

#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace ts
{
    class RoadNetwork;
    struct RoadSplitResult;

    class TrafficManager
    {
    public:
        [[nodiscard]] std::uint64_t revision() const
        {
            return m_revision;
        }

        void clear();
        // Scenario loader restores policy, not derived geometry.
        void restoreScenarioPolicies(std::vector<JunctionConnections> policies)
        {
            m_junctions = std::move(policies);
            for (auto& j: m_junctions)
                j.connections.clear();
            ++m_revision;
        }

        const JunctionConnections* getJunction(NodeId nodeId) const;

        // Refresh the derived editor view without changing the policy revision.
        void refreshJunction(NodeId nodeId, std::span<const LaneConnection> resolvedConnections);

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
        std::uint64_t m_revision = 0;

        JunctionConnections* findJunction(NodeId nodeId);

        std::vector<JunctionConnections> m_junctions;
    };
}
