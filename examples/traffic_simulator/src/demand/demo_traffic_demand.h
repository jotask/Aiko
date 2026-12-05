#pragma once

#include "demand/traffic_demand_system.h"
#include "road/road_network.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

namespace ts
{
    // Only called during demo initialization, never during an editor rebuild.
    inline void buildDemoTrafficDemand(const RoadNetwork& roads,
                                       const LaneNetwork& lanes,
                                       TrafficDemandSystem& demand)
    {
        if (!demand.spawners().empty() || !demand.receivers().empty())
            return;

        // The demo has four external terminal nodes. Discover them from
        // topology, rather than assuming a segment ID or lane direction.
        std::vector<NodeId> terminals;
        for (const auto& node : roads.nodes())
        {
            std::size_t degree = 0;
            for (const auto& segment : roads.segments())
                if (segment.startId == node.id || segment.endId == node.id)
                    ++degree;
            if (degree == 1)
                terminals.push_back(node.id);
        }

        constexpr float EndInset = 5.0f;
        constexpr std::array<float, 4> Intervals{2.0f, 3.0f, 2.5f, 3.5f};
        constexpr std::array<float, 4> Speeds{35.0f, 45.0f, 40.0f, 50.0f};
        for (const auto& lane : lanes.lanes())
        {
            if (lane.samples.size() < 2 || !std::isfinite(lane.length) || lane.length <= 0.0f)
                continue;
            const float inset = std::min(EndInset / lane.length, 0.25f);
            if (std::find(terminals.begin(), terminals.end(), lane.endNodeId) != terminals.end())
                demand.addReceiver(lane.id, 1.0f - inset);
        }

        // Register receivers first so the first simulation update can route
        // to any reachable exit, including exits created later by the editor.
        for (const auto& lane : lanes.lanes())
        {
            if (lane.samples.size() < 2 || !std::isfinite(lane.length) || lane.length <= 0.0f)
                continue;
            // Keep the original four entry streams and leave the adjacent
            // lane available for controlled lane-change experiments.
            if (lane.id.index != 0) continue;
            if (std::find(terminals.begin(), terminals.end(), lane.startNodeId) == terminals.end())
                continue;
            const float inset = std::min(EndInset / lane.length, 0.25f);
            const auto index = demand.spawners().size();
            demand.addSpawner(lane.id, inset);
            auto& spawner = demand.spawners().back();
            spawner.interval = Intervals[index % Intervals.size()];
            spawner.speedKmh = Speeds[index % Speeds.size()];
            spawner.vehicleType = index % 4 == 2 ? VehicleType::Van : index % 4 == 3 ? VehicleType::LightTruck : VehicleType::Car;
            spawner.driverStyle = index % 4 == 0 ? DriverStyle::Assertive : index % 4 == 3 ? DriverStyle::Cautious : DriverStyle::Normal;
            // Stagger initial departures; subsequent timing uses the normal
            // demand system. Destination 0 means any reachable receiver.
            spawner.elapsed = spawner.interval - 0.25f * static_cast<float>(1 + index % 4);
        }
    }
}
