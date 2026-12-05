#pragma once
#include "demand/traffic_demand_system.h"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <vector>

namespace ts
{
    struct TrafficSample
    {
        double seconds     = 0;
        std::size_t active = 0, stopped = 0, insideStopped = 0, conflicts = 0, blocked = 0, stopHeld = 0, signalHeld = 0, precedence = 0;
        std::uint64_t spawned = 0, arrived = 0, cancelled = 0, laneChanges = 0;
        float meanKmh = 0;
        JourneyCounts journeys{};
        CityMetrics city{};
        CitizenMetrics citizens{};
        std::size_t citizenCount=0,walkingCount=0;
        std::size_t cityBuildings=0,cityWorkers=0,cityCargo=0;
        double cargoInTransit=0;
        double ringOuterVehicleSeconds = 0, ringInnerVehicleSeconds = 0;
        double delayVehicleSeconds = 0; // cumulative time stopped, not free-flow travel delay
    };
    class TrafficStatistics
    {
    public:
        const TrafficSample& latest() const
        {
            return m_latest;
        }
        const std::vector<TrafficSample>& history() const
        {
            return m_history;
        }
        void tick(float dt, const VehicleSystem& vehicles, const TrafficDemandSystem& demand)
        {
            std::size_t stopped = 0;
            for (const auto& v: vehicles.vehicles())
                if (v.speed < 0.15f)
                    ++stopped;
            m_time += dt;
            m_delay += dt * stopped;
            for (const auto& v: vehicles.vehicles())
                if (v.part == VehiclePathPart::Lane && v.laneIndex < v.trip.route.lanes.size())
                {
                    const auto& lane = v.trip.route.lanes[v.laneIndex];
                    if (const auto* ring = roundaboutFor(vehicles.roundabouts(), lane))
                    {
                        if (ring->sector(lane)->inward(lane) == 0)
                            m_outer += dt;
                        else
                            m_inner += dt;
                    }
                }
            if (m_time + 1e-5 < m_next)
                return;
            m_next += 1.0;
            TrafficSample s{};
            s.seconds             = m_time;
            s.active              = vehicles.vehicles().size();
            s.stopped             = stopped;
            s.delayVehicleSeconds = m_delay;
            s.cancelled           = vehicles.cancelled();
            s.laneChanges         = vehicles.laneChangesCompleted();
            for (const auto& v: vehicles.vehicles())
            {
                s.meanKmh += v.speed * 3.6f;
                if (v.part == VehiclePathPart::Connection && v.speed < 0.15f)
                    ++s.insideStopped;
            }
            if (s.active)
                s.meanKmh /= static_cast<float>(s.active);
            s.journeys = demand.journeys().counts();
            s.city=demand.city().metrics();s.citizens=demand.city().citizenMetrics();s.citizenCount=demand.city().citizens().size();s.walkingCount=demand.city().walkingCount();s.cityBuildings=demand.city().buildings().size();s.cityWorkers=demand.city().workers().size();s.cityCargo=demand.city().cargoJobs().size();s.cargoInTransit=demand.city().inTransitUnits();
            s.ringOuterVehicleSeconds = m_outer;
            s.ringInnerVehicleSeconds = m_inner;
            s.spawned                 = demand.totalSpawned();
            s.arrived                 = demand.totalArrived();
            s.conflicts               = vehicles.junctionWaitingCount();
            s.blocked                 = vehicles.junctionBlockedExitCount();
            s.stopHeld                = vehicles.junctionStopWaitingCount();
            s.signalHeld              = vehicles.junctionSignalWaitingCount();
            s.precedence              = vehicles.junctionPrecedenceWaitingCount();
            m_latest                  = s;
            if (m_history.size() >= 36000)
                m_history.erase(m_history.begin(), m_history.begin() + 1000);
            m_history.push_back(s);
        }
        bool exportCsv(const char* path) const
        {
            std::ofstream out(path);
            out << "seconds,active,stopped,inside_stopped,mean_kmh,spawned,arrived,cancelled,lane_changes,conflicts,blocked,stop_held,signal_held,precedence,stopped_vehicle_seconds,requested,pending,journey_active,journey_arrived,journey_cancelled,rejected,mean_queue_s,mean_travel_s,ring_outer_vehicle_seconds,ring_inner_vehicle_seconds,buildings,workers_away,cargo_jobs,delivered_units,lost_units,deliveries,failed_deliveries,commutes,returns,failed_commutes,cargo_in_transit,citizens,walking,walk_requested,walk_arrived,walk_cancelled,walked_metres,walk_seconds,car_legs,shopping_visits,shopping_returns,stranded\n";
            for (const auto& s: m_history)
                out << s.seconds << ',' << s.active << ',' << s.stopped << ',' << s.insideStopped << ',' << s.meanKmh << ',' << s.spawned << ',' << s.arrived << ',' << s.cancelled << ',' << s.laneChanges << ',' << s.conflicts << ',' << s.blocked << ',' << s.stopHeld << ',' << s.signalHeld << ',' << s.precedence << ',' << s.delayVehicleSeconds << ',' << s.journeys.requested << ',' << s.journeys.pending << ',' << s.journeys.active << ',' << s.journeys.arrived << ',' << s.journeys.cancelled << ',' << s.journeys.rejected << ',' << s.journeys.meanQueue() << ',' << s.journeys.meanTravel() << ',' << s.ringOuterVehicleSeconds << ',' << s.ringInnerVehicleSeconds << ',' << s.cityBuildings << ',' << s.cityWorkers << ',' << s.cityCargo << ',' << s.city.deliveredUnits << ',' << s.city.lostUnits << ',' << s.city.deliveries << ',' << s.city.failedDeliveries << ',' << s.city.commutes << ',' << s.city.returns << ',' << s.city.failedCommutes << ',' << s.cargoInTransit << ',' << s.citizenCount << ',' << s.walkingCount << ',' << s.citizens.walkRequested << ',' << s.citizens.walkArrived << ',' << s.citizens.walkCancelled << ',' << s.citizens.walkedMetres << ',' << s.citizens.walkingSeconds << ',' << s.citizens.carLegs << ',' << s.citizens.shoppingVisits << ',' << s.citizens.shoppingReturns << ',' << s.citizens.stranded << '\n';
            out.close();
            return bool(out);
        }

    private:
        double m_time = 0, m_next = 1, m_delay = 0;
        double m_outer = 0, m_inner = 0;
        TrafficSample m_latest{};
        std::vector<TrafficSample> m_history;
    };
}
