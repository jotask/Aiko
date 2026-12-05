#pragma once
#include "diagnostics/traffic_statistics.h"
#include "lane/lane_network_builder.h"
#include "road/road_layout_builder.h"
#include "road/road_network.h"
#include "simulation/simulation_clock.h"
#include "traffic/traffic_manager.h"

#include <utility>

namespace ts
{
    // Owns the same simulation state in interactive and batch execution.
    // Rendering, UI and wall-clock playback are not dependencies.
    struct SimulationWorld
    {
        RoadNetwork roads;
        TrafficManager traffic;
        TrafficDemandSystem demand;
        VehicleSystem vehicles;
        LaneNetwork lanes;
        LaneConnectionSettings connectionSettings{};
        TrafficStatistics statistics;
        std::uint64_t ticks = 0;
        void rebuild()
        {
            auto layout = RoadLayoutBuilder::build(roads, roads.junctionCornerRadius());
            publishLanes(LaneNetworkBuilder::build(layout, connectionSettings, traffic));
        }
        void publishLanes(LaneNetwork next)
        {
            demand.networkChanged(lanes, next, vehicles, roads.pendingSplits());
            lanes = std::move(next);
            roads.clearPendingSplits();
        }
        void restartTraffic()
        {
            vehicles.restartScenarioTraffic();
            demand.restartScenarioTraffic();
            statistics = TrafficStatistics{};
            ticks      = 0;
        }
        void step()
        {
            constexpr float dt = static_cast<float>(SimulationClock::StepSeconds);
            vehicles.update(dt, lanes, [&](const Vehicle& v) { demand.received(v, demand.time() + dt); });
            demand.update(dt, lanes, vehicles);
            statistics.tick(dt, vehicles, demand);
            ++ticks;
        }
    };
}
