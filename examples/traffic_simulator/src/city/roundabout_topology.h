#pragma once
#include "lane/lane_network.h"

#include <algorithm>
#include <functional>
#include <vector>

namespace ts
{
    // Deliberately recognize only an unambiguous single-lane one-way cycle.
    // A user explicitly applies roundabout priority; topology alone cannot
    // tell whether an arbitrary one-way city block is a roundabout.
    class RoundaboutTopology
    {
    public:
        template<class Valid>
        static std::vector<LaneId> find(const LaneNetwork& network, NodeId at, Valid&& valid)
        {
            std::vector<LaneId> found, path;
            unsigned matches = 0, visits = 0;
            const auto oneWay = [&](const LaneId& id) { return std::count_if(network.lanes().begin(), network.lanes().end(), [&](const auto& l) { return l.id.segmentId == id.segmentId; }) == 1; };
            for (const auto& first: network.lanes())
            {
                if (first.startNodeId != at || !oneWay(first.id))
                    continue;
                path = {first.id};
                std::vector<NodeId> seen{at};
                const auto search = [&](auto&& self, const Lane& lane) -> void
                {
                    if (++visits > 2048 || matches > 1 || path.size() > 32)
                        return;
                    if (lane.endNodeId == at)
                    {
                        if (path.size() >= 3 && valid(at, LaneConnectionId{lane.id, first.id}))
                        {
                            ++matches;
                            found = path;
                        }
                        return;
                    }
                    if (std::find(seen.begin(), seen.end(), lane.endNodeId) != seen.end())
                        return;
                    seen.push_back(lane.endNodeId);
                    for (const auto& link: network.connections())
                    {
                        if (link.id.from != lane.id || link.turnType == LaneTurnType::UTurn || !oneWay(link.id.to) || !valid(link.nodeId, link.id))
                            continue;
                        const auto* next = network.getLane(link.id.to);
                        if (!next)
                            continue;
                        path.push_back(next->id);
                        self(self, *next);
                        path.pop_back();
                        if (matches > 1 || visits > 2048)
                            break;
                    }
                    seen.pop_back();
                };
                search(search, first);
                if (matches > 1 || visits > 2048)
                    break;
            }
            return matches == 1 && visits <= 2048 ? found : std::vector<LaneId>{};
        }
    };
}
