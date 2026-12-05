#pragma once
#include "city/city_traffic_models.h"
#include "policy/driving_policy.h"
#include "vehicle.h"

#include <algorithm>
#include <cmath>
#include <optional>

namespace ts
{
    class LaneChangePlanner
    {
    public:
        // A proposed transition must finish on a legal route, with sufficient
        // remaining road on both lanes, before either destination/stop line.
        template<class Valid>
        static std::optional<LaneChange> propose(const Vehicle& v, const Lane& from, const Lane& to, const LaneNetwork& network, float length, bool& strategic, const LaneGraph& graph, const TrafficCalibration& calibration, float requestDistance, const DrivingPolicy& policy, const RoundaboutRegistry& rings, Valid&& valid)
        {
            strategic = false;
            auto map  = LaneStationMap::build(from, to);
            if (!map || v.width > to.width || !std::isfinite(length) || length <= 0)
                return std::nullopt;
            const float finish = v.distance + length, targetStart = map->target(v.distance), targetFinish = map->target(finish);
            const auto& route     = v.trip.route;
            const float sourceEnd = v.laneIndex + 1 == route.lanes.size() ? v.trip.endDistance : from.length;
            if (finish + requestDistance + v.length * .5f > sourceEnd || targetFinish + requestDistance + v.length * .5f > to.length)
                return std::nullopt;
            const auto* destination = network.getLane(route.lanes.back());
            if (!destination || destination->length <= 0)
                return std::nullopt;
            const TrafficEndpoint origin{0, to.id, targetStart / to.length, true};
            const TrafficEndpoint receiver{v.receiver, destination->id, v.trip.endDistance / destination->length, true};
            auto trip = findTrafficRoute(graph, network, origin, receiver);
            if (!trip || trip->route.lanes.empty())
                return std::nullopt;
            trip = planPolicyRoute(*trip, network, rings, policy, v.policyRoll, v.type, valid);
            if (!trip)
                return std::nullopt;
            if (trip->route.lanes.size() == 1 && trip->endDistance < targetFinish + v.length * .5f)
                return std::nullopt;
            const auto mode = policy.effective(v.policyRoll, v.type);
            if (const auto* ring = roundaboutFor(rings, from.id); ring && mode != RoundaboutLanePolicy::Legacy)
            {
                const auto* sector         = ring->sector(from.id);
                const auto exit            = plannedExit(*ring, route, v.laneIndex, network);
                const auto alternativeExit = plannedExit(*ring, trip->route, 0, network);
                if (exit != alternativeExit)
                    return std::nullopt;
                const auto desired = desiredInward(policy, mode, *ring, from.id, exit);
                const auto before  = std::abs(int(sector->inward(from.id)) - int(desired));
                const auto after   = std::abs(int(sector->inward(to.id)) - int(desired));
                if (after > before)
                    return std::nullopt; // no discretionary policy violation
                strategic = after < before;
            }
            const auto sameRoad = [](const LaneId& a, const LaneId& b) { return a.segmentId == b.segmentId && a.direction == b.direction; };
            const bool hasNext  = v.laneIndex + 1 < route.lanes.size() && trip->route.lanes.size() > 1;
            const bool sameNext = hasNext && sameRoad(route.lanes[v.laneIndex + 1], trip->route.lanes[1]);
            double remaining    = 0;
            for (std::size_t i = v.laneIndex; i < route.lanes.size(); ++i)
            {
                const auto* l = network.getLane(route.lanes[i]);
                if (!l)
                    return std::nullopt;
                remaining += std::max(0.0f, (i + 1 == route.lanes.size() ? v.trip.endDistance : l->length) - (i == v.laneIndex ? v.distance : 0));
                if (i < route.connections.size())
                {
                    const auto* c = network.getConnection(route.connections[i]);
                    if (!c)
                        return std::nullopt;
                    remaining += c->length;
                }
            }
            // Look at the actual upcoming movement. On multilane approaches
            // prepare toward the lane serving the intended turn. The alternate
            // route must really contain the same next road (no illegal shortcuts).
            if ((calibration.mandatoryLanes || policy.keepRight) && sameNext && hasNext && !roundaboutFor(rings, from.id))
            {
                const auto* link = network.getConnection(route.connections[v.laneIndex]);
                unsigned outer   = from.id.index;
                for (const auto& l: network.lanes())
                    if (sameRoad(l.id, from.id))
                        outer = std::max(outer, l.id.index);
                if (link)
                {
                    unsigned wanted = from.id.index;
                    if (calibration.mandatoryLanes && (link->turnType == LaneTurnType::Left || link->turnType == LaneTurnType::UTurn))
                        wanted = 0;
                    else if (calibration.mandatoryLanes && link->turnType == LaneTurnType::Right)
                        wanted = outer;
                    else if (policy.keepRight && v.policyRoll < policy.compliance)
                        wanted = outer;
                    strategic |= std::abs(int(to.id.index) - int(wanted)) < std::abs(int(from.id.index) - int(wanted));
                }
            }
            // An adjacent lane may restore a more direct route where the
            // current lane cannot serve the desired movement at all.
            if (calibration.mandatoryLanes && !roundaboutFor(rings, from.id))
                strategic |= CityFlowPolicy::strategicLane(static_cast<float>(remaining), static_cast<float>(trip->route.length));
            if (!strategic && !sameNext)
                return std::nullopt;
            return LaneChange{std::move(*trip), v.distance, length, std::move(*map)};
        }
    };
}
