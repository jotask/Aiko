#pragma once

#include "junction_conflict_matrix.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <vector>

namespace ts
{
    // Topology and geometry only. Explicit traffic regulations are applied
    // separately by VehicleSystem so live sign/signal changes take effect.
    class RoadContinuationModel
    {
    public:
        void rebuild(const LaneNetwork& network, const JunctionConflictMatrix& conflicts, float minimumLaneLength)
        {
            m_nodes.clear();
            struct Node
            {
                std::set<SegmentId> segments;
                std::vector<const Lane*> incoming, outgoing;
                std::vector<const LaneConnection*> movements;
            };
            std::map<NodeId, Node> nodes;
            for (const auto& lane: network.lanes())
            {
                auto& start = nodes[lane.startNodeId];
                start.segments.insert(lane.id.segmentId);
                start.outgoing.push_back(&lane);
                auto& end = nodes[lane.endNodeId];
                end.segments.insert(lane.id.segmentId);
                end.incoming.push_back(&lane);
            }
            for (const auto& link: network.connections())
                nodes[link.nodeId].movements.push_back(&link);
            for (const auto& [id, node]: nodes)
            {
                const auto n = node.movements.size();
                // No branches, merges, splits, missing links or U-turns.
                // A bend is still a continuation when lanes map one-to-one
                // and the swept movement envelopes are disjoint. Short lanes
                // remain conservative because footprints can span nodes.
                if (id == InvalidNodeId || node.segments.size() != 2 || n == 0 || node.incoming.size() != n || node.outgoing.size() != n)
                    continue;
                bool valid        = true;
                const auto usable = [&](const Lane* lane) { return lane && std::isfinite(lane->length) && lane->length >= (n == 1 ? 1.0f : minimumLaneLength) && lane->samples.size() >= 2; };
                for (const auto* lane: node.incoming)
                {
                    if (!usable(lane) || std::count_if(node.movements.begin(), node.movements.end(), [&](const auto* m) { return m->id.from == lane->id; }) != 1)
                        valid = false;
                }
                for (const auto* lane: node.outgoing)
                {
                    if (!usable(lane) || std::count_if(node.movements.begin(), node.movements.end(), [&](const auto* m) { return m->id.to == lane->id; }) != 1)
                        valid = false;
                }
                for (std::size_t i = 0; valid && i < n; ++i)
                {
                    const auto& a = *node.movements[i];
                    if (a.turnType == LaneTurnType::UTurn || a.id.from.segmentId == a.id.to.segmentId || !conflicts.validMovement(id, a.id))
                    {
                        valid = false;
                        break;
                    }
                    for (std::size_t j = i + 1; j < n; ++j)
                        if (conflicts.conflicts(id, a.id, node.movements[j]->id))
                        {
                            valid = false;
                            break;
                        }
                }
                if (valid)
                    m_nodes.insert(id);
            }
        }
        bool contains(NodeId node) const
        {
            return m_nodes.contains(node);
        }
        const std::set<NodeId>& nodes() const
        {
            return m_nodes;
        }

    private:
        std::set<NodeId> m_nodes;
    };
}
