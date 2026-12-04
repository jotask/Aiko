#pragma once

#include "vehicle.h"
#include "navigation/lane_sampler.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace ts
{
    class VehicleSystem
    {
    public:
        static constexpr std::size_t MaxVehicles = 1000;
        const std::vector<Vehicle>& vehicles() const { return m_vehicles; }
        std::uint64_t cancelled() const { return m_cancelled; }
        void clear() { m_cancelled += m_vehicles.size(); m_vehicles.clear(); }

        bool spawn(TrafficRoute trip, TrafficEndpointId source, TrafficEndpointId receiver, float speed)
        {
            if (m_vehicles.size() >= MaxVehicles || trip.route.lanes.empty() ||
                trip.route.connections.size() + 1 != trip.route.lanes.size() ||
                !std::isfinite(speed) || speed <= 0.0f) return false;
            const float distance = trip.startDistance;
            m_vehicles.push_back({.id = m_nextId++, .source = source, .receiver = receiver,
                .trip = std::move(trip), .distance = distance, .speed = speed});
            return true;
        }

        static std::optional<LaneSample> pose(const Vehicle& v, const LaneNetwork& network)
        {
            if (v.part == VehiclePathPart::Lane)
            {
                const auto* lane = network.getLane(v.trip.route.lanes[v.laneIndex]);
                return lane ? LaneSampler::sample(lane->samples, v.distance) : std::nullopt;
            }
            const auto* link = network.getConnection(v.trip.route.connections[v.laneIndex]);
            return link ? LaneSampler::sample(link->samples, v.distance) : std::nullopt;
        }

        template<class Arrival>
        void update(float dt, const LaneNetwork& network, Arrival&& arrival)
        {
            if (!std::isfinite(dt) || dt <= 0.0f) return;
            std::erase_if(m_vehicles, [&](Vehicle& v)
            {
                const auto result = advance(v, dt * v.speed, network);
                if (result == Result::Arrived) arrival(v.receiver);
                if (result == Result::Invalid) ++m_cancelled;
                return result != Result::Moving;
            });
        }

    private:
        enum class Result { Moving, Arrived, Invalid };
        static Result advance(Vehicle& v, float remaining, const LaneNetwork& network)
        {
            const auto& route = v.trip.route;
            // Each loop consumes distance or advances to the next path part.
            while (v.laneIndex < route.lanes.size())
            {
                float limit = 0.0f;
                const bool finalLane = v.laneIndex + 1 == route.lanes.size();
                if (v.part == VehiclePathPart::Lane)
                {
                    const auto* lane = network.getLane(route.lanes[v.laneIndex]);
                    if (!lane) return Result::Invalid;
                    limit = finalLane ? v.trip.endDistance : lane->length;
                }
                else
                {
                    const auto* link = network.getConnection(route.connections[v.laneIndex]);
                    if (!link) return Result::Invalid;
                    limit = link->length;
                }
                if (!std::isfinite(limit) || limit < v.distance) return Result::Invalid;
                const float available = limit - v.distance;
                if (remaining < available)
                {
                    v.distance += remaining;
                    return Result::Moving;
                }
                remaining -= available;
                if (v.part == VehiclePathPart::Lane && finalLane) return Result::Arrived;
                v.distance = 0.0f;
                if (v.part == VehiclePathPart::Lane) v.part = VehiclePathPart::Connection;
                else { v.part = VehiclePathPart::Lane; ++v.laneIndex; }
            }
            return Result::Invalid;
        }
        std::vector<Vehicle> m_vehicles;
        VehicleId m_nextId = 1;
        std::uint64_t m_cancelled = 0;
    };
}
