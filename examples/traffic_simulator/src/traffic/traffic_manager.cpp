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
        m_overrides.clear();
    }

    bool TrafficManager::setConnectionRule(NodeId nodeId, const LaneConnectionId& id, ConnectionRule rule)
    {
        if (nodeId == InvalidNodeId || !id.from.isValid() || !id.to.isValid() || id.from == id.to)
        {
            return false;
        }

        if (rule != ConnectionRule::Automatic && rule != ConnectionRule::Enabled && rule != ConnectionRule::Disabled)
        {
            return false;
        }

        const auto it = std::find_if(m_overrides.begin(), m_overrides.end(), [&](const LaneConnectionOverride& entry) { return entry.nodeId == nodeId && entry.connectionId == id; });

        if (rule == ConnectionRule::Automatic)
        {
            if (it != m_overrides.end())
            {
                m_overrides.erase(it);
            }

            return true;
        }

        if (it != m_overrides.end())
        {
            it->rule = rule;
        }
        else
        {
            m_overrides.push_back({.nodeId = nodeId, .connectionId = id, .rule = rule});
        }

        return true;
    }

    ConnectionRule TrafficManager::connectionRule(NodeId nodeId, const LaneConnectionId& id) const
    {
        const auto it = std::find_if(m_overrides.begin(), m_overrides.end(), [&](const LaneConnectionOverride& entry) { return entry.nodeId == nodeId && entry.connectionId == id; });

        return it != m_overrides.end() ? it->rule : ConnectionRule::Automatic;
    }

    void TrafficManager::resetLane(NodeId nodeId, const LaneId& from)
    {
        std::erase_if(m_overrides, [&](const LaneConnectionOverride& entry) { return entry.nodeId == nodeId && entry.connectionId.from == from; });
    }

    void TrafficManager::resetJunction(NodeId nodeId)
    {
        std::erase_if(m_overrides, [nodeId](const LaneConnectionOverride& entry) { return entry.nodeId == nodeId; });
    }

    void TrafficManager::pruneInvalidOverrides(const RoadNetwork& network)
    {
        std::erase_if(m_overrides,
                      [&](const LaneConnectionOverride& entry)
                      {
                          if (network.getNode(entry.nodeId) == nullptr)
                          {
                              return true;
                          }

                          return !isLaneValidAtNode(network, entry.connectionId.from, entry.nodeId, true) || !isLaneValidAtNode(network, entry.connectionId.to, entry.nodeId, false);
                      });
    }
}
