#pragma once
#include "city/roundabout_topology.h"
#include "navigation/traffic_route.h"
#include "vehicle/vehicle_properties.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <vector>

namespace ts
{
    enum class RoundaboutLanePolicy
    {
        Legacy,
        OutsideOnly,
        ExitAware
    };
    struct DrivingPolicy
    {
        RoundaboutLanePolicy roundabout = RoundaboutLanePolicy::Legacy;
        unsigned compliance = 100, prepareExits = 1;
        bool trucksOutside = false;
        bool keepRight     = false;
        bool valid() const
        {
            return static_cast<unsigned>(roundabout) <= 2 && compliance <= 100 && prepareExits >= 1 && prepareExits <= 4;
        }
        RoundaboutLanePolicy effective(unsigned roll, VehicleType type) const
        {
            if (roll % 100 >= compliance)
                return RoundaboutLanePolicy::Legacy;
            if (trucksOutside && type == VehicleType::LightTruck && roundabout != RoundaboutLanePolicy::Legacy)
                return RoundaboutLanePolicy::OutsideOnly;
            return roundabout;
        }
    };
    using RoundaboutRegistry = std::map<NodeId, RoundaboutDefinition>;
    inline const RoundaboutDefinition* roundaboutFor(const RoundaboutRegistry& rings, const LaneId& id)
    {
        for (const auto& [node, ring]: rings)
        {
            (void) node;
            if (ring.contains(id))
                return &ring;
        }
        return nullptr;
    }
    inline NodeId plannedExit(const RoundaboutDefinition& ring, const LaneRoute& route, std::size_t index, const LaneNetwork& network)
    {
        for (std::size_t i = index; i + 1 < route.lanes.size() && ring.contains(route.lanes[i]); ++i)
            if (!ring.contains(route.lanes[i + 1]))
                if (const auto* l = network.getLane(route.lanes[i]))
                    return l->endNodeId;
        return InvalidNodeId;
    }
    inline unsigned desiredInward(const DrivingPolicy& policy, RoundaboutLanePolicy mode, const RoundaboutDefinition& ring, const LaneId& lane, NodeId exit)
    {
        const auto* sector = ring.sector(lane);
        return sector && sector->laneCount > 1 && mode == RoundaboutLanePolicy::ExitAware && ring.exitsTo(lane, exit) > policy.prepareExits ? 1u : 0u;
    }
    // Optimize lane assignments along the existing road itinerary, without
    // introducing fictional graph edges. All emitted movements exist in the
    // lane network and use the ordinary reservation/conflict machinery.
    template<class Valid>
    std::optional<TrafficRoute> planPolicyRoute(const TrafficRoute& base, const LaneNetwork& network, const RoundaboutRegistry& rings, const DrivingPolicy& policy, unsigned roll, VehicleType type, Valid&& valid)
    {
        const auto mode   = policy.effective(roll, type);
        const auto& route = base.route;
        if (mode == RoundaboutLanePolicy::Legacy || route.lanes.size() < 2 || std::none_of(route.lanes.begin(), route.lanes.end(), [&](const auto& id) { return roundaboutFor(rings, id) != nullptr; }))
            return base;
        struct Choice
        {
            const Lane* lane;
            double cost      = std::numeric_limits<double>::infinity();
            std::size_t prev = 0;
        };
        std::vector<std::vector<Choice>> layers(route.lanes.size());
        const auto first = network.getLane(route.lanes.front()), last = network.getLane(route.lanes.back());
        if (!first || !last)
            return std::nullopt;
        layers.front().push_back({first, first->length - base.startDistance});
        for (std::size_t i = 1; i < layers.size(); ++i)
        {
            const auto& id       = route.lanes[i];
            const auto* ring     = roundaboutFor(rings, id);
            const auto* ringPrev = roundaboutFor(rings, route.lanes[i - 1]);
            const auto exit      = ring ? plannedExit(*ring, route, i, network) : InvalidNodeId;
            for (const auto& lane: network.lanes())
            {
                if (lane.id.segmentId != id.segmentId || lane.id.direction != id.direction || (i + 1 == layers.size() && lane.id != last->id))
                    continue;
                const auto* sector     = ring ? ring->sector(lane.id) : nullptr;
                const unsigned inward  = sector ? sector->inward(lane.id) : 0;
                const unsigned desired = sector ? desiredInward(policy, mode, *ring, lane.id, exit) : 0;
                Choice choice{&lane};
                for (std::size_t j = 0; j < layers[i - 1].size(); ++j)
                {
                    const auto& old = layers[i - 1][j];
                    if (!std::isfinite(old.cost))
                        continue;
                    const auto* prior = ringPrev ? ringPrev->sector(old.lane->id) : nullptr;
                    // Never cut directly from an inner lane to an exit. Existing
                    // vehicles starting inside may work their way outward.
                    if (prior && ringPrev != ring && prior->inward(old.lane->id) > 0)
                        continue;
                    if (mode == RoundaboutLanePolicy::OutsideOnly && inward > 0 && (!prior || ringPrev != ring || prior->inward(old.lane->id) < inward))
                        continue;
                    const LaneConnectionId movement{old.lane->id, lane.id};
                    const auto* link = network.getConnection(movement);
                    if (!link || !valid(link->nodeId, movement))
                        continue;
                    const double physical = link->length + (i + 1 == layers.size() ? base.endDistance : lane.length);
                    const double bias     = sector ? std::abs(double(inward) - desired) * std::max(40.0, double(lane.length) * .8) : 0;
                    const double cost     = old.cost + physical + bias;
                    if (cost < choice.cost)
                    {
                        choice.cost = cost;
                        choice.prev = j;
                    }
                }
                if (std::isfinite(choice.cost))
                    layers[i].push_back(choice);
            }
            if (layers[i].empty())
                return std::nullopt;
        }
        TrafficRoute out = base;
        out.route.length = 0;
        std::size_t j    = 0;
        for (std::size_t i = layers.size(); i-- > 0;)
        {
            const auto& c      = layers[i][j];
            out.route.lanes[i] = c.lane->id;
            out.route.length += c.lane->length;
            j = c.prev;
        }
        for (std::size_t i = 0; i < out.route.connections.size(); ++i)
        {
            out.route.connections[i] = {out.route.lanes[i], out.route.lanes[i + 1]};
            const auto* link         = network.getConnection(out.route.connections[i]);
            if (!link)
                return std::nullopt;
            out.route.length += link->length;
        }
        out.route.length -= base.startDistance + last->length - base.endDistance;
        if (!std::isfinite(out.route.length) || out.route.length <= 0)
            return std::nullopt;
        return out;
    }
}
