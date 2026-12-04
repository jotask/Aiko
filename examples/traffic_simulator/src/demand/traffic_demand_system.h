#pragma once

#include "vehicle_spawner.h"
#include "vehicle_receiver.h"
#include "vehicle/vehicle_system.h"
#include <algorithm>
#include <random>
#include <vector>

namespace ts
{
    class TrafficDemandSystem
    {
    public:
        std::vector<VehicleSpawner>& spawners() { return m_spawners; }
        std::vector<VehicleReceiver>& receivers() { return m_receivers; }
        const std::vector<VehicleSpawner>& spawners() const { return m_spawners; }
        const std::vector<VehicleReceiver>& receivers() const { return m_receivers; }
        void addSpawner(LaneId lane, float fraction)
        {
            m_spawners.push_back({.endpoint = {m_nextId++, lane, std::clamp(fraction, 0.0f, 1.0f), true}});
        }
        void addReceiver(LaneId lane, float fraction)
        {
            m_receivers.push_back({.endpoint = {m_nextId++, lane, std::clamp(fraction, 0.0f, 1.0f), true}});
        }
        void networkChanged(const LaneNetwork& network, VehicleSystem& vehicles)
        {
            vehicles.clear();
            m_graph.rebuild(network);
            for (auto& s : m_spawners) s.elapsed = 0.0f;
        }
        void received(TrafficEndpointId id)
        {
            for (auto& r : m_receivers) if (r.endpoint.id == id) { ++r.received; break; }
        }
        void update(float dt, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            for (auto& s : m_spawners)
            {
                if (!s.endpoint.enabled || !network.getLane(s.endpoint.lane)) continue;
                const float interval = std::max(0.1f, s.interval);
                s.elapsed += dt;
                if (s.elapsed < interval) continue;
                s.elapsed = 0.0f; // no burst after a blocked spawn
                if (vehicles.vehicles().size() >= VehicleSystem::MaxVehicles) continue;
                // Avoid spawning directly on another vehicle on the same lane.
                const auto* lane = network.getLane(s.endpoint.lane);
                const float origin = s.endpoint.fraction * lane->length;
                const bool occupied = std::any_of(vehicles.vehicles().begin(), vehicles.vehicles().end(), [&](const Vehicle& v)
                {
                    return v.part == VehiclePathPart::Lane && v.trip.route.lanes[v.laneIndex] == s.endpoint.lane &&
                        std::abs(v.distance - origin) < 5.0f;
                });
                if (occupied) continue;
                // Shuffle receiver indices, then take the first reachable one.
                std::vector<std::size_t> candidates;
                for (std::size_t i = 0; i < m_receivers.size(); ++i)
                {
                    const auto& r = m_receivers[i].endpoint;
                    if (r.enabled && (s.destination == 0 || s.destination == r.id)) candidates.push_back(i);
                }
                std::shuffle(candidates.begin(), candidates.end(), m_random);
                for (const auto index : candidates)
                {
                    const auto& r = m_receivers[index].endpoint;
                    auto trip = findTrafficRoute(m_graph, network, s.endpoint, r);
                    if (!trip) continue;
                    if (vehicles.spawn(std::move(*trip), s.endpoint.id, r.id, s.speedKmh / 3.6f)) ++s.spawned;
                    break;
                }
            }
        }
    private:
        TrafficEndpointId m_nextId = 1;
        std::vector<VehicleSpawner> m_spawners;
        std::vector<VehicleReceiver> m_receivers;
        LaneGraph m_graph;
        std::mt19937 m_random{42};
    };
}
