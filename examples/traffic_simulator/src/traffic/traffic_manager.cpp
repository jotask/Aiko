#include "traffic_manager.h"

#include "road/road_network.h"

#include <algorithm>

namespace ts
{
    namespace
    {
        bool isLaneValidAtNode(const RoadNetwork& network, const LaneId& id, NodeId nodeId, bool incoming)
        {
            if (!id.isValid())
            {
                return false;
            }

            const RoadSegment* segment = network.getSegment(id.segmentId);

            if (segment == nullptr)
            {
                return false;
            }

            if (id.direction != LaneDirection::Forward && id.direction != LaneDirection::Backward)
            {
                return false;
            }

            const bool backward = id.direction == LaneDirection::Backward;

            const uint32_t laneCount = backward ? segment->profile.backwardLaneCount : segment->profile.forwardLaneCount;

            if (id.index >= laneCount)
            {
                return false;
            }

            const NodeId start = backward ? segment->endId : segment->startId;

            const NodeId end = backward ? segment->startId : segment->endId;

            return incoming ? end == nodeId : start == nodeId;
        }
    }

    void TrafficManager::clear()
    {
        ++m_revision;
        m_junctions.clear();
    }

    const JunctionConnections* TrafficManager::getJunction(NodeId nodeId) const
    {
        const auto it = std::find_if(m_junctions.begin(), m_junctions.end(), [nodeId](const JunctionConnections& junction) { return junction.nodeId == nodeId; });

        return it != m_junctions.end() ? &*it : nullptr;
    }

    JunctionConnections* TrafficManager::findJunction(NodeId nodeId)
    {
        const auto it = std::find_if(m_junctions.begin(), m_junctions.end(), [nodeId](const JunctionConnections& junction) { return junction.nodeId == nodeId; });

        return it != m_junctions.end() ? &*it : nullptr;
    }

    void TrafficManager::refreshJunction(NodeId nodeId, std::span<const LaneConnection> resolvedConnections)
    {
        auto* junction = findJunction(nodeId);
        if (!junction)
        {
            m_junctions.push_back({.nodeId = nodeId});
            junction = &m_junctions.back();
        }
        junction->connections.clear();
        for (const auto& connection: resolvedConnections)
        {
            if (connection.nodeId == nodeId)
                junction->connections.push_back({.id = connection.id});
        }
        // Keep invalid explicit additions visible so they can be removed.
        for (const auto& definition: junction->enabledOverrides)
        {
            if (!hasConnection(nodeId, definition.id))
                junction->connections.push_back(definition);
        }
    }

    bool TrafficManager::hasConnection(NodeId nodeId, const LaneConnectionId& id) const
    {
        const JunctionConnections* junction = getJunction(nodeId);

        if (junction == nullptr)
        {
            return false;
        }

        return std::any_of(junction->connections.begin(), junction->connections.end(), [&](const LaneConnectionDefinition& connection) { return connection.id == id; });
    }

    bool TrafficManager::addConnection(NodeId nodeId, const LaneConnectionId& id)
    {
        if (nodeId == InvalidNodeId || !id.from.isValid() || !id.to.isValid() || id.from == id.to)
            return false;
        auto* junction = findJunction(nodeId);
        if (!junction || hasConnection(nodeId, id))
            return false;
        std::erase_if(junction->disabledOverrides, [&](const auto& entry) { return entry.id == id; });
        junction->enabledOverrides.push_back({.id = id});
        junction->connections.push_back({.id = id});
        ++m_revision;
        return true;
    }

    bool TrafficManager::removeConnection(NodeId nodeId, const LaneConnectionId& id)
    {
        auto* junction = findJunction(nodeId);
        if (!junction || !hasConnection(nodeId, id))
            return false;
        const auto matches = [&](const auto& entry) { return entry.id == id; };
        std::erase_if(junction->enabledOverrides, matches);
        if (junction->automatic && !std::any_of(junction->disabledOverrides.begin(), junction->disabledOverrides.end(), matches))
            junction->disabledOverrides.push_back({.id = id});
        std::erase_if(junction->connections, matches);
        ++m_revision;
        return true;
    }

    bool TrafficManager::clearJunction(NodeId nodeId)
    {
        JunctionConnections* junction = findJunction(nodeId);

        if (junction == nullptr)
        {
            return false;
        }

        junction->connections.clear();
        junction->enabledOverrides.clear();
        junction->disabledOverrides.clear();
        junction->automatic = false;

        ++m_revision;
        return true;
    }

    void TrafficManager::regenerateJunction(NodeId nodeId)
    {
        if (std::erase_if(m_junctions, [nodeId](const JunctionConnections& junction) { return junction.nodeId == nodeId; }) > 0)
            ++m_revision;
    }

    void TrafficManager::remapSplitSegment(const RoadSplitResult& split)
    {
        ++m_revision;
        for (auto& junction: m_junctions)
        {
            const SegmentId replacement = junction.nodeId == split.startId ? split.firstId : junction.nodeId == split.endId ? split.secondId : InvalidSegmentId;
            if (replacement == InvalidSegmentId)
                continue;
            for (auto* definitions: {&junction.connections, &junction.enabledOverrides, &junction.disabledOverrides})
                for (auto& connection: *definitions)
                {
                    if (connection.id.from.segmentId == split.originalId)
                        connection.id.from.segmentId = replacement;
                    if (connection.id.to.segmentId == split.originalId)
                        connection.id.to.segmentId = replacement;
                }
        }
    }

    void TrafficManager::pruneInvalidConnections(const RoadNetwork& network)
    {
        if (std::erase_if(m_junctions, [&](const JunctionConnections& junction) { return network.getNode(junction.nodeId) == nullptr; }) > 0)
            ++m_revision;

        for (JunctionConnections& junction: m_junctions)
        {
            for (auto* definitions: {&junction.connections, &junction.enabledOverrides, &junction.disabledOverrides})
                if (std::erase_if(*definitions, [&](const LaneConnectionDefinition& connection) { return !isLaneValidAtNode(network, connection.id.from, junction.nodeId, true) || !isLaneValidAtNode(network, connection.id.to, junction.nodeId, false); }) > 0)
                    ++m_revision;
        }
    }

}
