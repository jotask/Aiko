#pragma once

#include "journey_ledger.h"
#include "city/city_system.h"
#include "navigation/congestion_router.h"
#include "vehicle/vehicle_system.h"
#include "vehicle_receiver.h"
#include "vehicle_spawner.h"

#include <algorithm>
#include <cstdint>
#include <map>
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
        CitySystem& city(){return m_city;}
        const CitySystem& city() const{return m_city;}
        BuildingId addBuilding(BuildingKind kind,LaneId lane,float fraction,const LaneNetwork& network)
        {
            auto b=CitySystem::defaults(kind,{m_nextId,lane,fraction,true});
            std::erase_if(b.resources,[&](const auto& s){return s.resource>m_city.resources().size();});
            return addBuilding(std::move(b),network);
        }
        BuildingId addBuilding(Building b,const LaneNetwork& network)
        {
            b.access.id=m_nextId;
            if(!m_city.add(std::move(b),network))return 0;
            return m_nextId++;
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
            m_city.remapAccess([&](auto& access){remapEndpointAfterSplit(access,previous,network,splits);});
            m_city.rebuildPedestrians(network,m_time);
            vehicles.setCitizenCrossingDemand({});
            m_graph.rebuild(network);
            m_router.clear();
            m_rerouteElapsed = 0;
            vehicles.networkChanged(previous, network, m_graph,
                                    [&](TrafficEndpointId id) -> const TrafficEndpoint*
                                    {
                                        for (const auto& r: m_receivers)
                                            if (r.endpoint.id == id) return &r.endpoint;
                                        if(const auto* b=m_city.find(id))return &b->access;
                                        return nullptr;
                                    });
        }
        void restartScenarioTraffic()
        {
            m_totalSpawned = m_totalArrived = 0;
            m_journeys = JourneyLedger{};
            m_city.restart();
            m_time                          = 0;
            m_runSeed                       = m_seed;
            m_router.clear();
            m_rerouteElapsed = m_departureElapsed = 0;
            for (auto& s: m_spawners)
            {
                s.spawned         = 0;
                s.elapsed         = std::isfinite(s.interval) && s.interval >= .1f ? std::clamp(s.initialElapsed, 0.0, double(s.interval)) : 0.0;
                s.requestSequence = 0;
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
        const JourneyLedger& journeys() const
        {
            return m_journeys;
        }
        double time() const
        {
            return m_time;
        }
        std::uint64_t seed() const
        {
            return m_seed;
        }
        void setSeed(std::uint64_t seed)
        {
            m_seed = seed;
        } // applied on restart
        void received(const Vehicle& v, double now)
        {
            m_journeys.arrive(v.id, now);
            received(v.receiver, v.type);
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
            m_time += dt;
            m_journeys.reconcile(vehicles.vehicles(), m_time);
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
            // Cancel requests whose source/destination no longer exists. Disabled
            // endpoints are held, not deleted. A removed facility visit is terminal.
            for (const auto& [source, ids]: m_journeys.queues())
                for (auto id: ids)
                {
                    const auto* r = m_journeys.get(id);
                    if (!r || r->state != JourneyState::Pending)
                        continue;
                    const auto& q = r->request;
                    if(buildingJourney(q.origin))
                    {
                        if(!m_city.ownsJourney(id)||!m_city.find(q.source)||!m_city.find(q.destination))m_journeys.cancel(id,m_time,JourneyBlock::Removed);
                        continue;
                    }
                    auto* site = receiver(source);
                    const bool exists = q.origin == JourneyOrigin::Spawner ? spawner(source) != nullptr : site && site->facility.configured() && site->facility.emitDepartures && std::any_of(site->facility.parked.begin(), site->facility.parked.end(), [&](const auto& p) { return p.pendingJourney == id; });
                    if (!exists || (q.destination && !receiver(q.destination)))
                        m_journeys.cancel(id, m_time, JourneyBlock::Removed);
                }
            m_journeys.compact();
            m_city.update(dt,m_time,m_journeys,network,m_graph,vehicles,m_runSeed);
            // Exogenous arrivals are generated BEFORE capacity/admission checks.
            // The keyed draw has no shared mutable RNG state.
            for (std::size_t stream = 0; stream < m_spawners.size(); ++stream)
            {
                auto& s = m_spawners[stream];
                if (!s.endpoint.enabled)
                    continue;
                if (!std::isfinite(s.interval) || s.interval < .1f || s.interval > 3600 || !std::isfinite(s.speedKmh) || s.speedKmh <= 0)
                    continue;
                s.elapsed += dt;
                while (s.elapsed + 1e-7 >= s.interval)
                {
                    s.elapsed = std::max(0.0, s.elapsed - double(s.interval));
                    JourneyRequest q{s.endpoint.id, s.destination, JourneyOrigin::Spawner, s.vehicleType, s.driverStyle, s.speedKmh / 3.6f, m_time, false, s.requestSequence++};
                    if (!q.destination)
                    {
                        std::vector<TrafficEndpointId> candidates;
                        for (const auto& r: m_receivers)
                            if (r.endpoint.enabled && r.facility.accepts(q.type) && (!s.freightOnly || (q.type != VehicleType::Car && (r.facility.kind == FacilityKind::Commercial || r.facility.kind == FacilityKind::Industrial))) && findTrafficRoute(m_graph, network, s.endpoint, r.endpoint))
                                candidates.push_back(r.endpoint.id);
                        if (!candidates.empty())
                            q.destination = candidates[journeyDraw(m_runSeed, stream, q.streamSequence) % candidates.size()];
                    }
                    const auto* dest      = receiver(q.destination);
                    const bool compatible = dest && dest->facility.accepts(q.type) && (!s.freightOnly || (q.type != VehicleType::Car && (dest->facility.kind == FacilityKind::Commercial || dest->facility.kind == FacilityKind::Industrial)));
                    m_journeys.create(q, !dest ? JourneyBlock::NoDestination : !compatible ? JourneyBlock::InvalidConfig : JourneyBlock::None);
                }
            }
            // Endogenous departures are linked to a parked visit and cannot
            // release capacity until the vehicle really enters the network.
            m_departureElapsed += dt;
            if (m_departureElapsed >= 1.0f)
            {
                m_departureElapsed -= 1.0f;
                for (auto& site: m_receivers)
                {
                    auto& f = site.facility;
                    if (!site.endpoint.enabled || !f.configured() || !f.emitDepartures)
                        continue;
                    for (auto& p: f.parked)
                    {
                        if (p.remaining > 0)
                            continue;
                        const auto* existing = m_journeys.get(p.pendingJourney);
                        if (existing && existing->state == JourneyState::Pending)
                            continue;
                        // Explicitly rejected requests remain terminal until the
                        // next restart; removed destinations can be reconsidered.
                        if (existing && existing->state == JourneyState::Rejected)
                            continue;
                        JourneyRequest q{site.endpoint.id, 0, JourneyOrigin::Facility, p.type, DriverStyle::Normal, 40.0f / 3.6f, m_time};
                        p.pendingJourney = m_journeys.create(q);
                        break; // bounded generation per facility
                    }
                }
            }
            std::map<TrafficEndpointId, std::size_t> inbound;
            for (const auto& v: vehicles.vehicles())
                ++inbound[v.receiver];
            // FIFO per origin, oldest head first across origins. A blocked
            // source does not prevent independent sources from being served.
            // Avoid systematic starvation when several streams share an entry.
            std::vector<JourneyId> heads;
            for (const auto& [source, ids]: m_journeys.queues())
            {
                (void) source;
                if (!ids.empty())
                    heads.push_back(ids.front());
            }
            std::sort(heads.begin(), heads.end(),
                      [&](auto a, auto b)
                      {
                          const auto* x = m_journeys.get(a);
                          const auto* y = m_journeys.get(b);
                          return x->request.requestedAt != y->request.requestedAt ? x->request.requestedAt < y->request.requestedAt : a < b;
                      });
            for (auto id: heads)
            {
                auto* r = m_journeys.get(id);
                if (!r || r->state != JourneyState::Pending)
                    continue;
                auto& q                = r->request;
                const auto source      = q.source;
                auto* s                = spawner(source);
                auto* site             = receiver(source);
                const bool cityTrip=buildingJourney(q.origin);
                const auto* building=cityTrip?m_city.find(source):nullptr;
                if(cityTrip&&!building){m_journeys.cancel(id,m_time,JourneyBlock::Removed);continue;}
                TrafficEndpoint origin = cityTrip?building->access:q.origin == JourneyOrigin::Spawner ? s->endpoint : site->endpoint;
                if(cityTrip && q.reverseOrigin)origin=CitySystem::reverseAccess(origin,network);
                if (!origin.enabled)
                {
                    m_journeys.block(r->id, JourneyBlock::SourceDisabled);
                    continue;
                }
                if (q.origin == JourneyOrigin::Facility)
                {
                    auto reverse           = origin;
                    reverse.lane.direction = origin.lane.direction == LaneDirection::Forward ? LaneDirection::Backward : LaneDirection::Forward;
                    reverse.lane.index     = 0;
                    reverse.fraction       = 1.0f - origin.fraction;
                    if (!q.destination)
                    {
                        for (const auto& o: {reverse, origin})
                        {
                            for (const auto& exit: m_receivers)
                                if (exit.endpoint.enabled && !exit.facility.configured() && exit.endpoint.id != source && findTrafficRoute(m_graph, network, o, exit.endpoint))
                                {
                                    q.destination   = exit.endpoint.id;
                                    q.reverseOrigin = o.lane != origin.lane;
                                    break;
                                }
                            if (q.destination)
                                break;
                        }
                    }
                    if (q.reverseOrigin)
                        origin = reverse;
                }
                const TrafficEndpoint* destination=nullptr;
                if(cityTrip)
                {
                    const auto* dest=m_city.find(q.destination);
                    if(!dest){m_journeys.cancel(id,m_time,JourneyBlock::Removed);continue;}
                    destination=&dest->access;
                    // A previously booked departure may need a different road
                    // direction after a split/relocation. Never change its destination.
                    if(!findTrafficRoute(m_graph,network,origin,*destination))
                    {
                        const auto reverse=CitySystem::routeAccess(*building,*dest,network,m_graph);
                        if(!reverse){m_journeys.block(id,JourneyBlock::NoRoute);continue;}
                        q.reverseOrigin=*reverse;origin=*reverse?CitySystem::reverseAccess(building->access,network):building->access;
                    }
                }
                else
                {
                    auto* dest=receiver(q.destination);
                    if(!dest){m_journeys.block(r->id,JourneyBlock::NoDestination);continue;}
                    if(!dest->endpoint.enabled){m_journeys.block(r->id,JourneyBlock::DestinationDisabled);continue;}
                    if(!dest->facility.accepts(q.type)||(q.origin==JourneyOrigin::Facility&&dest->facility.configured())){m_journeys.block(r->id,JourneyBlock::InvalidConfig);continue;}
                    if(!dest->facility.available(inbound[q.destination])){m_journeys.block(r->id,JourneyBlock::FacilityFull);continue;}
                    destination=&dest->endpoint;
                }
                if (vehicles.vehicles().size() >= VehicleSystem::MaxVehicles)
                {
                    m_journeys.block(r->id, JourneyBlock::VehicleLimit);
                    continue;
                }
                const auto* lane = network.getLane(origin.lane);
                if (!lane)
                {
                    m_journeys.block(r->id, JourneyBlock::NoRoute);
                    continue;
                }
                const auto properties = vehicles.calibratedProperties(q.type, q.style);
                if (!vehicles.canSpawn(network, origin.lane, origin.fraction * lane->length, properties.length, properties.driver.minimumGap))
                {
                    m_journeys.block(r->id, JourneyBlock::EntryFull);
                    continue;
                }
                auto trip = m_congestionRouting ? m_router.find(m_graph, network, origin, *destination) : findTrafficRoute(m_graph, network, origin, *destination);
                if (!trip)
                {
                    m_journeys.block(r->id, JourneyBlock::NoRoute);
                    continue;
                }
                const unsigned policyRoll = static_cast<unsigned>(journeyDraw(m_runSeed, q.source, q.origin == JourneyOrigin::Spawner ? q.streamSequence : r->id) % 100);
                trip                      = vehicles.applyDrivingPolicy(*trip, network, policyRoll, q.type);
                if (!trip)
                {
                    m_journeys.block(r->id, JourneyBlock::NoRoute);
                    continue;
                }
                const double metres = trip->route.length;
                if (!vehicles.spawn(std::move(*trip), source, q.destination, q.desiredSpeed, network, q.type, q.style, policyRoll))
                {
                    m_journeys.block(r->id, JourneyBlock::EntryFull);
                    continue;
                }
                m_journeys.admit(r->id, vehicles.vehicles().back().id, m_time, metres);
                ++m_totalSpawned;
                ++inbound[q.destination];
                if(cityTrip)m_city.admitted(id);
                else if (q.origin == JourneyOrigin::Spawner) ++s->spawned; else
                {
                    auto& f = site->facility;
                    auto p  = std::find_if(f.parked.begin(), f.parked.end(), [&](const auto& visit) { return visit.pendingJourney == r->id; });
                    if (p != f.parked.end())
                    {
                        f.parked.erase(p);
                        ++f.departures;
                    }
                }
            }
            m_journeys.compact();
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
        JourneyLedger m_journeys;
        CitySystem m_city;
        double m_time        = 0;
        std::uint64_t m_seed = 42, m_runSeed = 42;
        VehicleSpawner* spawner(TrafficEndpointId id)
        {
            auto i = std::find_if(m_spawners.begin(), m_spawners.end(), [&](const auto& s) { return s.endpoint.id == id; });
            return i == m_spawners.end() ? nullptr : &*i;
        }
        VehicleReceiver* receiver(TrafficEndpointId id)
        {
            auto i = std::find_if(m_receivers.begin(), m_receivers.end(), [&](const auto& r) { return r.endpoint.id == id; });
            return i == m_receivers.end() ? nullptr : &*i;
        }
    };
}
