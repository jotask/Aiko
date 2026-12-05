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
            s.journeys   = demand.journeys().counts();
            s.spawned    = demand.totalSpawned();
            s.arrived    = demand.totalArrived();
            s.conflicts  = vehicles.junctionWaitingCount();
            s.blocked    = vehicles.junctionBlockedExitCount();
            s.stopHeld   = vehicles.junctionStopWaitingCount();
            s.signalHeld = vehicles.junctionSignalWaitingCount();
            s.precedence = vehicles.junctionPrecedenceWaitingCount();
            m_latest     = s;
            if (m_history.size() >= 36000)
                m_history.erase(m_history.begin(), m_history.begin() + 1000);
            m_history.push_back(s);
        }
        bool exportCsv(const char* path) const
        {
            std::ofstream out(path);
            out << "seconds,active,stopped,inside_stopped,mean_kmh,spawned,arrived,cancelled,lane_changes,conflicts,blocked,stop_held,signal_held,precedence,stopped_vehicle_seconds,requested,pending,journey_active,journey_arrived,journey_cancelled,rejected,mean_queue_s,mean_travel_s\n";
            for (const auto& s: m_history)
                out << s.seconds << ',' << s.active << ',' << s.stopped << ',' << s.insideStopped << ',' << s.meanKmh << ',' << s.spawned << ',' << s.arrived << ',' << s.cancelled << ',' << s.laneChanges << ',' << s.conflicts << ',' << s.blocked << ',' << s.stopHeld << ',' << s.signalHeld << ',' << s.precedence << ',' << s.delayVehicleSeconds << ',' << s.journeys.requested << ',' << s.journeys.pending << ',' << s.journeys.active << ',' << s.journeys.arrived << ',' << s.journeys.cancelled << ',' << s.journeys.rejected << ',' << s.journeys.meanQueue() << ',' << s.journeys.meanTravel() << '\n';
            out.close();
            return bool(out);
        }

    private:
        double m_time = 0, m_next = 1, m_delay = 0;
        TrafficSample m_latest{};
        std::vector<TrafficSample> m_history;
    };
}
