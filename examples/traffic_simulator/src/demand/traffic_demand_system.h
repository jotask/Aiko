#pragma once

#include "vehicle/vehicle_system.h"
#include "vehicle_receiver.h"
#include "vehicle_spawner.h"

#include <algorithm>
#include <random>
#include <vector>

namespace ts
{
    class TrafficDemandSystem
    {
    public:
        std::vector<VehicleSpawner>& spawners()
        {
            return m_spawners;
        }
        std::vector<VehicleReceiver>& receivers()
        {
            return m_receivers;
        }
        const std::vector<VehicleSpawner>& spawners() const
        {
            return m_spawners;
        }
        const std::vector<VehicleReceiver>& receivers() const
        {
            return m_receivers;
        }
        void addSpawner(LaneId lane, float fraction)
        {
            m_spawners.push_back({.endpoint = {m_nextId++, lane, std::clamp(fraction, 0.0f, 1.0f), true}});
        }
        void addReceiver(LaneId lane, float fraction)
        {
            m_receivers.push_back({.endpoint = {m_nextId++, lane, std::clamp(fraction, 0.0f, 1.0f), true}});
        }
        void networkChanged(const LaneNetwork& previous, const LaneNetwork& network, VehicleSystem& vehicles, std::span<const RoadSplitResult> splits)
        {
            for (auto& s: m_spawners)
                remapEndpointAfterSplit(s.endpoint, previous, network, splits);
            for (auto& r: m_receivers)
                remapEndpointAfterSplit(r.endpoint, previous, network, splits);
            m_graph.rebuild(network);
            vehicles.networkChanged(previous, network, m_graph,
                                    [&](TrafficEndpointId id) -> const TrafficEndpoint*
                                    {
                                        for (const auto& r: m_receivers)
                                            if (r.endpoint.id == id)
                                                return &r.endpoint;
                                        return nullptr;
                                    });
        }
        void restartScenarioTraffic()
        {
            m_totalSpawned = m_totalArrived = 0;
            m_random.seed(42);
            for (auto& s: m_spawners)
            {
                s.spawned = 0;
                s.elapsed = 0;
            }
            for (auto& r: m_receivers)
                r.received = 0;
        }
        std::uint64_t totalSpawned() const
        {
            return m_totalSpawned;
        }
        std::uint64_t totalArrived() const
        {
            return m_totalArrived;
        }
        void received(TrafficEndpointId id)
        {
            ++m_totalArrived;
            for (auto& r: m_receivers)
                if (r.endpoint.id == id)
                {
                    ++r.received;
                    break;
                }
        }
        void update(float dt, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            for (auto& s: m_spawners)
            {
                if (!s.endpoint.enabled || !network.getLane(s.endpoint.lane))
                    continue;
                const float interval = std::max(0.1f, s.interval);
                s.elapsed += dt;
                if (s.elapsed < interval)
                    continue;
                s.elapsed = 0.0f; // no burst after a blocked spawn
                if (vehicles.vehicles().size() >= VehicleSystem::MaxVehicles)
                    continue;
                const auto* lane      = network.getLane(s.endpoint.lane);
                const float origin    = s.endpoint.fraction * lane->length;
                const auto properties = vehicleProperties(s.vehicleType, s.driverStyle);
                if (!vehicles.canSpawn(network, s.endpoint.lane, origin, properties.length, properties.driver.minimumGap))
                    continue;
                // Shuffle receiver indices, then take the first reachable one.
                std::vector<std::size_t> candidates;
                for (std::size_t i = 0; i < m_receivers.size(); ++i)
                {
                    const auto& r = m_receivers[i].endpoint;
                    if (r.enabled && (s.destination == 0 || s.destination == r.id))
                        candidates.push_back(i);
                }
                std::shuffle(candidates.begin(), candidates.end(), m_random);
                for (const auto index: candidates)
                {
                    const auto& r = m_receivers[index].endpoint;
                    auto trip     = findTrafficRoute(m_graph, network, s.endpoint, r);
                    if (!trip)
                        continue;
                    if (vehicles.spawn(std::move(*trip), s.endpoint.id, r.id, s.speedKmh / 3.6f, network, s.vehicleType, s.driverStyle))
                    {
                        ++s.spawned;
                        ++m_totalSpawned;
                    }
                    break;
                }
            }
        }

    private:
        std::uint64_t m_totalSpawned = 0, m_totalArrived = 0;
        TrafficEndpointId m_nextId = 1;
        std::vector<VehicleSpawner> m_spawners;
        std::vector<VehicleReceiver> m_receivers;
        LaneGraph m_graph;
        std::mt19937 m_random{42};
    };
}
