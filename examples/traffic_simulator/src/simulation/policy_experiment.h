#pragma once
#include "simulation/simulation_world.h"

#include <cstdint>
#include <fstream>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

namespace ts
{
    inline bool sameExternalDemand(const JourneyLedger& a, const JourneyLedger& b)
    {
        using Entry        = std::tuple<std::uint64_t, std::uint64_t, std::uint64_t, VehicleType, DriverStyle, float, double>;
        const auto extract = [](const JourneyLedger& ledger)
        {
            std::vector<Entry> out;
            for (const auto& [id, r]: ledger.records())
                if (r.request.origin == JourneyOrigin::Spawner)
                {
                    (void) id;
                    const auto& q = r.request;
                    out.emplace_back(q.source, q.streamSequence, q.destination, q.type, q.style, q.desiredSpeed, q.requestedAt);
                }
            return out;
        };
        return extract(a) == extract(b);
    }
    inline bool setExperimentMode(SimulationWorld& world, RoundaboutLanePolicy mode)
    {
        auto p       = world.vehicles.drivingPolicy();
        p.roundabout = mode;
        p.compliance = 100;
        return world.vehicles.setDrivingPolicy(p);
    }
    inline bool writePolicyComparison(const SimulationWorld& a, const SimulationWorld& b, const std::string& prefix)
    {
        if (prefix.empty() || a.ticks != b.ticks || a.demand.seed() != b.demand.seed() || !sameExternalDemand(a.demand.journeys(), b.demand.journeys()))
            return false;
        std::ofstream out(prefix + "_comparison.csv");
        out << "policy,seed,ticks,requested,pending,active,arrived,cancelled,rejected,mean_queue_s,mean_travel_s,outer_vehicle_s,inner_vehicle_s,city_deliveries,city_delivered_units,city_lost_units,city_commutes,city_returns\n";
        const auto row = [&](const char* name, const SimulationWorld& w)
        {
            const auto& c = w.demand.journeys().counts();
            const auto& s = w.statistics.latest();
            out << name << ',' << w.demand.seed() << ',' << w.ticks << ',' << c.requested << ',' << c.pending << ',' << c.active << ',' << c.arrived << ',' << c.cancelled << ',' << c.rejected << ',' << c.meanQueue() << ',' << c.meanTravel() << ',' << s.ringOuterVehicleSeconds << ',' << s.ringInnerVehicleSeconds << ',' << w.demand.city().metrics().deliveries << ',' << w.demand.city().metrics().deliveredUnits << ',' << w.demand.city().metrics().lostUnits << ',' << w.demand.city().metrics().commutes << ',' << w.demand.city().metrics().returns << '\n';
        };
        row("outside_only", a);
        row("exit_aware", b);
        out.close();
        return bool(out) && a.statistics.exportCsv((prefix + "_outside_audit.csv").c_str()) && b.statistics.exportCsv((prefix + "_exit_aware_audit.csv").c_str()) && a.demand.journeys().exportCsv((prefix + "_outside_journeys.csv").c_str()) && b.demand.journeys().exportCsv((prefix + "_exit_aware_journeys.csv").c_str());
    }
    // Value-owned snapshots; no worker thread or shared mutable live state.
    class PolicyExperiment
    {
    public:
        bool start(const RoadNetwork& roads, const TrafficManager& traffic, const LaneNetwork& lanes, const TrafficDemandSystem& demand, const VehicleSystem& vehicles, const LaneConnectionSettings& settings, std::uint64_t ticks)
        {
            if (vehicles.roundabouts().empty() || ticks == 0)
                return false;
            m_a.emplace();
            m_a->roads              = roads;
            m_a->traffic            = traffic;
            m_a->lanes              = lanes;
            m_a->demand             = demand;
            m_a->vehicles           = vehicles;
            m_a->connectionSettings = settings;
            m_a->restartTraffic();
            m_b = *m_a;
            setExperimentMode(*m_a, RoundaboutLanePolicy::OutsideOnly);
            setExperimentMode(*m_b, RoundaboutLanePolicy::ExitAware);
            m_target  = ticks;
            m_running = true;
            return true;
        }
        bool running() const
        {
            return m_running;
        }
        void stop()
        {
            m_running = false;
        }
        bool complete() const
        {
            return m_a && m_b && m_target && m_a->ticks == m_target && m_b->ticks == m_target;
        }
        bool hasResult() const
        {
            return m_a && m_b;
        }
        double progress() const
        {
            return m_a && m_target ? double(m_a->ticks) / m_target : 0;
        }
        const SimulationWorld& outside() const
        {
            return *m_a;
        }
        const SimulationWorld& exitAware() const
        {
            return *m_b;
        }
        bool equalDemand() const
        {
            return complete() && sameExternalDemand(m_a->demand.journeys(), m_b->demand.journeys());
        }
        bool exportCsv(const std::string& prefix) const
        {
            return complete() && writePolicyComparison(*m_a, *m_b, prefix);
        }
        // Step a pair, so that a stopped experiment always has equal durations.
        void stepPair()
        {
            if (!m_running)
                return;
            m_a->step();
            m_b->step();
            if (m_a->ticks >= m_target)
                m_running = false;
        }

    private:
        std::optional<SimulationWorld> m_a, m_b;
        std::uint64_t m_target = 0;
        bool m_running         = false;
    };
}
