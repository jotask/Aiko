#pragma once
#include "city/city_traffic_models.h"
#include "vehicle.h"

#include <algorithm>
#include <cmath>
#include <optional>
namespace ts
{
    // Extract the existing lane proposal algorithm without changing policy.
    class LaneChangePlanner
    {
    public:
        static std::optional<LaneChange> propose(const Vehicle& v, const Lane& from, const Lane& to, const LaneNetwork& network, float length, bool& strategic, const LaneGraph& graph, const TrafficCalibration& calibration, float requestDistance)
        {
            strategic = false;
            if (!compatibleLaneChangeGeometry(from, to) || v.width > to.width || v.distance + length + requestDistance + v.length * .5f > std::min(from.length, to.length))
                return std::nullopt;
            const auto& route       = v.trip.route;
            const auto* destination = network.getLane(route.lanes.back());
            if (!destination || destination->length <= 0)
                return std::nullopt;
            const TrafficEndpoint origin{0, to.id, v.distance / to.length, true};
            const TrafficEndpoint receiver{v.receiver, destination->id, v.trip.endDistance / destination->length, true};
            auto trip = findTrafficRoute(graph, network, origin, receiver);
            if (!trip || trip->route.lanes.empty())
                return std::nullopt;
            if (trip->route.lanes.size() == 1 && trip->endDistance < v.distance + length + v.length * .5f)
                return std::nullopt;
            double remaining = 0;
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
            strategic = calibration.mandatoryLanes && CityFlowPolicy::strategicLane(static_cast<float>(remaining), static_cast<float>(trip->route.length));
            if (!strategic)
            {
                if (v.laneIndex + 1 >= route.lanes.size() || trip->route.lanes.size() < 2)
                    return std::nullopt;
                const auto next = route.lanes[v.laneIndex + 1], replacement = trip->route.lanes[1];
                if (next.segmentId != replacement.segmentId || next.direction != replacement.direction)
                    return std::nullopt;
            }
            return LaneChange{std::move(*trip), v.distance, length};
        }
    };
}
