#pragma once
#include "lane/lane_network.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace ts
{
    struct RoundaboutSector
    {
        LaneId representative;
        NodeId start, end;
        unsigned laneCount = 1, outer = 0;
        bool exit = false;
        bool contains(const LaneId& id) const
        {
            return id.segmentId == representative.segmentId && id.direction == representative.direction;
        }
        unsigned inward(const LaneId& id) const
        {
            return id.index > outer ? id.index - outer : outer - id.index;
        }
    };
    struct RoundaboutDefinition
    {
        std::vector<RoundaboutSector> sectors;
        const RoundaboutSector* sector(const LaneId& id) const
        {
            for (const auto& s: sectors)
                if (s.contains(id))
                    return &s;
            return nullptr;
        }
        bool contains(const LaneId& id) const
        {
            return sector(id) != nullptr;
        }
        bool containsNode(NodeId n) const
        {
            return std::any_of(sectors.begin(), sectors.end(), [&](const auto& s) { return s.start == n; });
        }
        // Number of exit opportunities from this sector through intended exit.
        unsigned exitsTo(const LaneId& id, NodeId exit) const
        {
            for (std::size_t i = 0; i < sectors.size(); ++i)
                if (sectors[i].contains(id))
                {
                    unsigned count = 0;
                    for (std::size_t j = 0; j < sectors.size(); ++j)
                    {
                        const auto& s = sectors[(i + j) % sectors.size()];
                        if (s.exit)
                            ++count;
                        if (s.end == exit)
                            return count;
                    }
                }
            return 0;
        }
    };
    class RoundaboutTopology
    {
    public:
        // Search road segments, not lane paths. Multiple lanes on one road do
        // not create duplicate cycles. Ambiguous city blocks remain rejected.
        template<class Valid>
        static RoundaboutDefinition detect(const LaneNetwork& network, NodeId at, Valid&& valid)
        {
            std::vector<const Lane*> roads;
            for (const auto& l: network.lanes())
                if (l.id.index == 0 && std::none_of(network.lanes().begin(), network.lanes().end(), [&](const auto& x) { return x.id.segmentId == l.id.segmentId && x.id.direction != l.id.direction; }))
                    roads.push_back(&l);
            const auto joins = [&](const Lane& a, const Lane& b) { return std::any_of(network.connections().begin(), network.connections().end(), [&](const auto& c) { return c.id.from.segmentId == a.id.segmentId && c.id.from.direction == a.id.direction && c.id.to.segmentId == b.id.segmentId && c.id.to.direction == b.id.direction && c.turnType != LaneTurnType::UTurn && valid(c.nodeId, c.id); }); };
            std::vector<const Lane*> path, found;
            std::vector<NodeId> seen{at};
            unsigned matches = 0, visits = 0;
            const auto search = [&](auto&& self, const Lane* first, const Lane* last) -> void
            {
                if (++visits > 4096 || matches > 1 || path.size() > 48)
                    return;
                if (last->endNodeId == at)
                {
                    if (path.size() >= 3 && joins(*last, *first))
                    {
                        ++matches;
                        found = path;
                    }
                    return;
                }
                if (std::find(seen.begin(), seen.end(), last->endNodeId) != seen.end())
                    return;
                seen.push_back(last->endNodeId);
                for (const auto* n: roads)
                    if (n->startNodeId == last->endNodeId && joins(*last, *n))
                    {
                        path.push_back(n);
                        self(self, first, n);
                        path.pop_back();
                        if (matches > 1 || visits > 4096)
                            break;
                    }
                seen.pop_back();
            };
            for (const auto* first: roads)
                if (first->startNodeId == at)
                {
                    path = {first};
                    search(search, first, first);
                    if (matches > 1 || visits > 4096)
                        break;
                }
            if (matches != 1 || visits > 4096)
                return {};
            double area = 0;
            for (std::size_t i = 0; i < found.size(); ++i)
            {
                if (found[i]->samples.empty() || found[(i + 1) % found.size()]->samples.empty())
                    return {};
                const auto p = found[i]->samples.front().position, q = found[(i + 1) % found.size()]->samples.front().position;
                area += double(p.x) * q.y - double(p.y) * q.x;
            }
            if (!std::isfinite(area) || std::abs(area) < 1)
                return {};
            RoundaboutDefinition ring;
            for (const auto* l: found)
            {
                const auto count = static_cast<unsigned>(std::count_if(network.lanes().begin(), network.lanes().end(), [&](const auto& x) { return x.id.segmentId == l->id.segmentId && x.id.direction == l->id.direction; }));
                // Lane 0 is travel-left. For a CCW ring the travel-right lane is outside.
                RoundaboutSector s{l->id, l->startNodeId, l->endNodeId, count, area > 0 ? count - 1 : 0, false};
                auto outside  = l->id;
                outside.index = s.outer;
                if (!network.getLane(outside))
                    return {};
                ring.sectors.push_back(s);
            }
            for (auto& s: ring.sectors)
                s.exit = std::any_of(network.connections().begin(), network.connections().end(), [&](const auto& c) { return s.contains(c.id.from) && !ring.contains(c.id.to) && valid(c.nodeId, c.id); });
            return ring;
        }
        template<class Valid>
        static std::vector<LaneId> find(const LaneNetwork& network, NodeId at, Valid&& valid)
        {
            const auto ring = detect(network, at, std::forward<Valid>(valid));
            std::vector<LaneId> lanes;
            for (const auto& s: ring.sectors)
                lanes.push_back(s.representative);
            return lanes;
        }
    };
}
