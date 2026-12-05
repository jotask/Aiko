#pragma once

#include "navigation/congestion_router.h"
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
            m_router.clear();
            m_rerouteElapsed = 0;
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
            m_router.clear();
            m_rerouteElapsed = m_departureElapsed = 0;
            for (auto& s: m_spawners)
            {
                s.spawned = 0;
                s.elapsed = 0;
            }
            for (auto& r: m_receivers)
            {
                r.received = 0;
                r.facility.restart();
            }
        }
        std::uint64_t totalSpawned() const
        {
            return m_totalSpawned;
        }
        std::uint64_t totalArrived() const
        {
            return m_totalArrived;
        }
        bool congestionRouting() const
        {
            return m_congestionRouting;
        }
        void setCongestionRouting(bool value)
        {
            m_congestionRouting = value;
            m_rerouteElapsed    = 0;
        }
        bool liveRerouting() const
        {
            return m_liveRerouting;
        }
        void setLiveRerouting(bool value)
        {
            m_liveRerouting = value;
        }
        void received(TrafficEndpointId id, VehicleType type = VehicleType::Car)
        {
            ++m_totalArrived;
            for (auto& r: m_receivers)
                if (r.endpoint.id == id)
                {
                    ++r.received;
                    r.facility.arrive(type);
                    break;
                }
        }
        void update(float dt, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            if (!std::isfinite(dt) || dt <= 0)
                return;
            for (auto& r: m_receivers)
                r.facility.tick(dt);
            if (m_congestionRouting)
            {
                m_router.update(dt, network, vehicles.vehicles());
                m_rerouteElapsed += dt;
                if (m_liveRerouting && m_rerouteElapsed >= 2)
                {
                    m_rerouteElapsed = 0;
                    vehicles.rerouteCongestion(m_router, network);
                }
            }
            // Count already en-route vehicles against off-road parking capacity.
            std::map<TrafficEndpointId, std::size_t> inbound;
            for (const auto& v: vehicles.vehicles())
                ++inbound[v.receiver];
            m_departureElapsed += dt;
            if (m_departureElapsed >= 1.0f)
            {
                m_departureElapsed = 0;
                for (auto& site: m_receivers)
                {
                    auto& f = site.facility;
                    if (!site.endpoint.enabled || !f.configured() || !f.emitDepartures)
                        continue;
                    const auto ready = std::find_if(f.parked.begin(), f.parked.end(), [](const auto& p) { return p.remaining <= 0; });
                    if (ready == f.parked.end())
                        continue;
                    LaneId reverse    = site.endpoint.lane;
                    reverse.direction = reverse.direction == LaneDirection::Forward ? LaneDirection::Backward : LaneDirection::Forward;
                    reverse.index     = 0;
                    // Prefer the reverse direction, but also try the current
                    // direction if a valid route exists on a one-way street.
                    for (const auto& originId: {reverse, site.endpoint.lane})
                    {
                        const auto* lane = network.getLane(originId);
                        if (!lane || lane->length <= 0)
                            continue;
                        const float fraction = originId == site.endpoint.lane ? site.endpoint.fraction : 1.0f - site.endpoint.fraction;
                        const TrafficEndpoint origin{site.endpoint.id, originId, fraction, true};
                        const auto properties = vehicles.calibratedProperties(ready->type, DriverStyle::Normal);
                        if (!vehicles.canSpawn(network, originId, fraction * lane->length, properties.length, properties.driver.minimumGap))
                            continue;
                        bool departed = false;
                        for (const auto& exit: m_receivers)
                        {
                            if (!exit.endpoint.enabled || exit.facility.configured() || exit.endpoint.id == site.endpoint.id)
                                continue;
                            auto route = m_congestionRouting ? m_router.find(m_graph, network, origin, exit.endpoint) : findTrafficRoute(m_graph, network, origin, exit.endpoint);
                            if (!route)
                                continue;
                            if (vehicles.spawn(std::move(*route), site.endpoint.id, exit.endpoint.id, 40.0f / 3.6f, network, ready->type, DriverStyle::Normal))
                            {
                                ++m_totalSpawned;
                                ++inbound[exit.endpoint.id];
                                ++f.departures;
                                f.parked.erase(ready);
                                departed = true;
                                break;
                            }
                        }
                        if (departed)
                            break;
                    }
                }
            }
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
                const auto properties = vehicles.calibratedProperties(s.vehicleType, s.driverStyle);
                if (!vehicles.canSpawn(network, s.endpoint.lane, origin, properties.length, properties.driver.minimumGap))
                    continue;
                // Shuffle receiver indices, then take the first reachable one.
                std::vector<std::size_t> candidates;
                for (std::size_t i = 0; i < m_receivers.size(); ++i)
                {
                    const auto& r = m_receivers[i].endpoint;
                    if (r.enabled && (s.destination == 0 || s.destination == r.id) && m_receivers[i].facility.accepts(s.vehicleType) && m_receivers[i].facility.available(inbound[r.id]) && (!s.freightOnly || (s.vehicleType != VehicleType::Car && (m_receivers[i].facility.kind == FacilityKind::Commercial || m_receivers[i].facility.kind == FacilityKind::Industrial))))
                        candidates.push_back(i);
                }
                std::shuffle(candidates.begin(), candidates.end(), m_random);
                for (const auto index: candidates)
                {
                    const auto& r = m_receivers[index].endpoint;
                    auto trip     = m_congestionRouting ? m_router.find(m_graph, network, s.endpoint, r) : findTrafficRoute(m_graph, network, s.endpoint, r);
                    if (!trip)
                        continue;
                    if (vehicles.spawn(std::move(*trip), s.endpoint.id, r.id, s.speedKmh / 3.6f, network, s.vehicleType, s.driverStyle))
                    {
                        ++s.spawned;
                        ++m_totalSpawned;
                        ++inbound[r.id];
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
        CongestionRouter m_router;
        bool m_congestionRouting = true, m_liveRerouting = false;
        float m_rerouteElapsed = 0, m_departureElapsed = 0;
        std::mt19937 m_random{42};
    };
}
