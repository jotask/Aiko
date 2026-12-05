#pragma once

#include "demand/demo_traffic_demand.h"
#include "lane/lane_network_builder.h"
#include "road/demo_road_network.h"
#include "road/road_layout_builder.h"
#include "simulation/simulation_world.h"
#include "traffic/traffic_manager.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace ts
{
    enum class ScenarioPreset
    {
        Empty,
        IDM,
        MOBIL,
        Uncontrolled,
        Priority,
        Stop,
        Signals,
        Merge,
        Roundabout,
        City,
        CityServices,
        MultilaneRoundabout, CityEconomy, MultimodalCity };
    inline constexpr const char* ScenarioNames[] = {"Empty sandbox", "IDM following", "MOBIL overtaking", "Uncontrolled intersection", "Priority and yield", "All-way STOP", "Traffic lights", "Merge laboratory", "Roundabout laboratory", "City stress test", "City services laboratory", "Multilane roundabout laboratory", "City economy laboratory", "Multimodal city laboratory"};

    // A staged world: failed preset generation or loading cannot destroy the live world.
    using ScenarioWorld = SimulationWorld;

    inline bool buildScenario(ScenarioPreset preset, ScenarioWorld& w, std::string& error)
    {
        w.vehicles.setRightOfWayEnabled(true);
        w.vehicles.setPredictiveApproachEnabled(true);
        w.vehicles.setGapAcceptanceEnabled(true);
        w.vehicles.setMobilEnabled(preset == ScenarioPreset::MOBIL || preset == ScenarioPreset::City || preset == ScenarioPreset::CityServices);
        if (preset == ScenarioPreset::Empty)
        {
            w.rebuild();
            return true;
        }
        if(preset==ScenarioPreset::CityEconomy||preset==ScenarioPreset::MultimodalCity)
        {
            // Directed city block: every building has a legal outbound and
            // return path without requiring an artificial U-turn.
            const std::array<NodeId,4> nodes{w.roads.addNode({-90,-90}),w.roads.addNode({90,-90}),w.roads.addNode({90,90}),w.roads.addNode({-90,90})};
            RoadProfile p{};p.forwardLaneCount=1;p.backwardLaneCount=0;p.speedLimitKmh=40;
            std::array<SegmentId,4> roads{};
            for(std::size_t i=0;i<roads.size();++i)
            {
                roads[i]=w.roads.addSegment(nodes[i],nodes[(i+1)%nodes.size()],p);
                if(roads[i]==InvalidSegmentId){error="City road geometry rejected";return false;}
            }
            w.rebuild();
            struct Site{BuildingKind kind;unsigned road;float fraction;};
            const Site sites[]={{BuildingKind::Extractor,0,.2f},{BuildingKind::Factory,0,.65f},{BuildingKind::Warehouse,1,.4f},{BuildingKind::Commercial,2,.2f},{BuildingKind::Residential,2,.65f},{BuildingKind::Office,3,.4f}};
            for(const auto& site:sites)
                if(!w.demand.addBuilding(site.kind,{roads[site.road],LaneDirection::Forward,0},site.fraction,w.lanes))
                {error="City building placement rejected";return false;}
            if(preset==ScenarioPreset::MultimodalCity)
            {
                if(!w.demand.addBuilding(BuildingKind::Parking,{roads[3],LaneDirection::Forward,0},.65f,w.lanes))
                {error="City parking placement rejected";return false;}
                auto& city=w.demand.city();
                for(const auto& [id,b]:city.buildings())
                {
                    auto draft=b;
                    if(b.kind==BuildingKind::Residential){draft.carOwnership=80;draft.walkingDistance=115;draft.shoppingInterval=70;draft.shoppingSeconds=20;}
                    if(b.kind==BuildingKind::Extractor||b.kind==BuildingKind::Factory)draft.jobs=0;
                    if(b.kind==BuildingKind::Warehouse)draft.jobs=2;
                    if(b.kind==BuildingKind::Commercial)draft.jobs=2;
                    if(b.kind==BuildingKind::Office){draft.jobs=10;draft.preferPublicParking=true;draft.parkingCapacity=0;draft.parkingWalkLimit=120;}
                    if(b.kind==BuildingKind::Parking)draft.parkingCapacity=12;
                    if(!city.configure(std::move(draft),w.lanes)){error="Multimodal building configuration rejected";return false;}
                }
            }
            LaneGraph graph;graph.rebuild(w.lanes);
            for(const auto& [id,a]:w.demand.city().buildings())
                for(const auto& [other,b]:w.demand.city().buildings())
                    if(id!=other&&!CitySystem::routeAccess(a,b,w.lanes,graph))
                    {error="City building access route unavailable";return false;}
            w.restartTraffic();return true;
        }
        if (preset == ScenarioPreset::City || preset == ScenarioPreset::CityServices)
        {
            buildDemoRoadNetwork(w.roads);
            w.rebuild();
            buildDemoTrafficDemand(w.roads, w.lanes, w.demand);
            if (preset == ScenarioPreset::CityServices)
            {
                for (std::size_t i = 0; i < w.demand.receivers().size(); ++i)
                {
                    auto& f          = w.demand.receivers()[i].facility;
                    f.kind           = static_cast<FacilityKind>(i % 5);
                    f.capacity       = 12;
                    f.dwellSeconds   = 20 + 10 * static_cast<float>(i % 4);
                    f.emitDepartures = f.configured();
                }
                for (auto& sp: w.demand.spawners())
                {
                    sp.interval = std::max(sp.interval, 5.0f);
                    if (sp.vehicleType == VehicleType::LightTruck)
                    {
                        sp.freightOnly = true;
                        sp.interval    = 15;
                        sp.destination = 0;
                    }
                }
                // Demonstrate a single crossing at the first connected node;
                // all other facilities/crossings are editable from the workspace.
                if (!w.lanes.connections().empty())
                    w.vehicles.setPedestrianCrossing(w.lanes.connections().front().nodeId, true, w.lanes, 20, 7);
                w.demand.setCongestionRouting(true);
                w.demand.setLiveRerouting(true);
                for (const auto& link: w.lanes.connections())
                {
                    if (w.vehicles.pedestrianCrossing(link.nodeId))
                        continue;
                    auto program = w.vehicles.automaticSignalProgram(link.nodeId, w.lanes);
                    if (program.phases.size() < 2 || !w.vehicles.setMovementSignalProgram(link.nodeId, program, w.lanes))
                        continue;
                    auto calibration            = w.vehicles.calibration();
                    calibration.adaptiveSignals = true;
                    w.vehicles.setCalibration(calibration);
                    break;
                }
            }
            if (w.demand.spawners().empty() || w.demand.receivers().empty())
            {
                error = "City preset has no valid endpoints";
                return false;
            }
            return true;
        }
        RoadProfile profile{};
        bool valid      = true;
        const auto node = [&](float x, float y)
        {
            const auto id = w.roads.addNode({x, y});
            valid &= id != InvalidNodeId;
            return id;
        };
        const auto road = [&](NodeId a, NodeId b, RoadProfile p) { valid &= w.roads.addSegment(a, b, p) != InvalidSegmentId; };
        std::vector<NodeId> terminals;
        NodeId center = InvalidNodeId;
        if (preset == ScenarioPreset::IDM || preset == ScenarioPreset::MOBIL)
        {
            profile.forwardLaneCount  = preset == ScenarioPreset::MOBIL ? 2 : 1;
            profile.backwardLaneCount = 0;
            profile.speedLimitKmh     = 70.0f;
            const auto a = node(-110, 0), b = node(0, 0), c = node(110, 0);
            road(a, b, profile);
            auto exitProfile             = profile;
            exitProfile.forwardLaneCount = 1;
            road(b, c, exitProfile);
            terminals = {a, c};
        }
        else if (preset == ScenarioPreset::Roundabout || preset == ScenarioPreset::MultilaneRoundabout)
        {
            const bool multi = preset == ScenarioPreset::MultilaneRoundabout;
            RoadProfile ring = profile;
            if (multi)
                ring.forwardLaneCount = 2;
            const float radius    = multi ? 82.0f : 28.0f;
            const float armRadius = multi ? 190.0f : 110.0f;
            std::array<SegmentId, 8> ringIds{};
            ring.backwardLaneCount = 0;
            ring.speedLimitKmh     = 25.0f;
            std::array<NodeId, 8> ids{};
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                const float a = static_cast<float>(i) * 3.14159265358979323846f / 4.0f;
                ids[i]        = node(radius * std::cos(a), radius * std::sin(a));
            }
            for (std::size_t i = 0; i < ids.size(); ++i)
            {
                if (!multi)
                {
                    road(ids[i], ids[(i + 1) % ids.size()], ring);
                    continue;
                }
                const float a = static_cast<float>(i) * 3.14159265358979323846f / 4.0f;
                const float b = a + 3.14159265358979323846f / 4.0f;
                const float h = 4.0f / 3.0f * radius * std::tan(3.14159265358979323846f / 16.0f);
                RoadCurve curve{};
                curve.type               = RoadCurveType::CubicBezier;
                curve.startControlOffset = {-h * std::sin(a), h * std::cos(a)};
                curve.endControlOffset   = {h * std::sin(b), -h * std::cos(b)};
                ringIds[i]               = w.roads.addSegment(ids[i], ids[(i + 1) % ids.size()], ring, curve);
                valid &= ringIds[i] != InvalidSegmentId;
            }
            for (std::size_t i = 0; i < ids.size(); i += 2)
            {
                const float a = static_cast<float>(i) * 3.14159265358979323846f / 4.0f;
                const auto t  = node(armRadius * std::cos(a), armRadius * std::sin(a));
                terminals.push_back(t);
                road(t, ids[i], profile);
            }
            if (multi && valid)
            {
                w.rebuild();
                for (std::size_t i = 1; i < ids.size(); i += 2)
                    for (unsigned lane = 0; lane < 2; ++lane)
                        w.traffic.addConnection(ids[i], {{ringIds[i - 1], LaneDirection::Forward, lane}, {ringIds[i], LaneDirection::Forward, 1 - lane}});
                w.rebuild();
                // The exact same geometry will be used in both experiment variants.
                if (!w.vehicles.configureRoundabout(ids[0], w.lanes))
                {
                    error = "Multilane ring topology could not be registered";
                    return false;
                }
                DrivingPolicy p{};
                p.roundabout = RoundaboutLanePolicy::ExitAware;
                w.vehicles.setDrivingPolicy(p);
            }
        }
        else if (preset == ScenarioPreset::Merge)
        {
            center                    = node(0, 0);
            profile.backwardLaneCount = 0;
            const auto a = node(-110, 0), b = node(-85, -85), c = node(110, 0);
            road(a, center, profile);
            road(b, center, profile);
            road(center, c, profile);
            terminals = {a, b, c};
        }
        else
        {
            center          = node(0, 0);
            const auto west = node(-110, 0), east = node(110, 0), south = node(0, -110), north = node(0, 110);
            road(west, center, profile);
            road(center, east, profile);
            road(south, center, profile);
            road(center, north, profile);
            terminals = {west, east, south, north};
        }
        if (!valid)
        {
            error = "Preset road geometry rejected by RoadNetwork";
            return false;
        }
        w.rebuild();
        if (w.lanes.connections().empty())
        {
            error = "Preset has no lane connections";
            return false;
        }
        const auto terminal = [&](NodeId id) { return std::find(terminals.begin(), terminals.end(), id) != terminals.end(); };
        std::map<NodeId, TrafficEndpointId> exitIds;
        for (const auto& lane: w.lanes.lanes())
        {
            if (lane.id.index != 0 || !terminal(lane.endNodeId) || lane.length < 20.0f)
                continue;
            w.demand.addReceiver(lane.id, 1.0f - 6.0f / lane.length);
            exitIds[lane.endNodeId] = w.demand.receivers().back().endpoint.id;
        }
        for (const auto& lane: w.lanes.lanes())
        {
            if (lane.id.index != 0 || !terminal(lane.startNodeId) || lane.length < 20.0f)
                continue;
            w.demand.addSpawner(lane.id, 6.0f / lane.length);
            auto& sp          = w.demand.spawners().back();
            sp.interval       = 8.0f;
            sp.speedKmh       = 45.0f;
            sp.initialElapsed = sp.elapsed = sp.interval - 0.7f * static_cast<float>(w.demand.spawners().size());
            if (preset == ScenarioPreset::IDM || preset == ScenarioPreset::MOBIL)
            {
                if (!exitIds.contains(terminals.back()))
                {
                    error = "Missing laboratory exit";
                    return false;
                }
                const auto destination = exitIds.at(terminals.back());
                sp.destination         = destination;
                sp.interval            = 12.0f;
                sp.speedKmh            = 20.0f;
                sp.initialElapsed = sp.elapsed = 12.0f;
                sp.vehicleType                 = VehicleType::Van;
                w.demand.addSpawner(lane.id, 6.0f / lane.length);
                auto& fast          = w.demand.spawners().back();
                fast.destination    = destination;
                fast.interval       = 12.0f;
                fast.speedKmh       = 65.0f;
                fast.initialElapsed = fast.elapsed = 8.0f;
            }
            else if (preset == ScenarioPreset::Merge)
            {
                if (!exitIds.contains(terminals.back()))
                {
                    error = "Missing merge exit";
                    return false;
                }
                sp.destination = exitIds.at(terminals.back());
            }
            else if (preset != ScenarioPreset::Roundabout && preset != ScenarioPreset::MultilaneRoundabout)
            {
                const auto it       = std::find(terminals.begin(), terminals.end(), lane.startNodeId);
                const auto opposite = terminals[static_cast<std::size_t>(it - terminals.begin()) ^ 1u];
                if (exitIds.contains(opposite))
                    sp.destination = exitIds.at(opposite);
            }
        }
        if (w.demand.spawners().empty() || w.demand.receivers().empty())
        {
            error = "Preset endpoints unavailable";
            return false;
        }
        if (preset == ScenarioPreset::Signals)
            w.vehicles.setSignalEnabled(center, true);
        for (const auto& link: w.lanes.connections())
        {
            const auto* lane = w.lanes.getLane(link.id.from);
            if (!lane || lane->samples.empty())
                continue;
            const auto& t = lane->samples.back().tangent;
            if (preset == ScenarioPreset::Priority && link.nodeId == center)
            {
                const bool main = std::abs(t.x) >= std::abs(t.y);
                w.vehicles.setApproachPriority(center, lane->id, main ? ApproachPriority::Priority : ApproachPriority::Yield);
                if (!main)
                    w.vehicles.setApproachSign(center, lane->id, JunctionSign::Yield);
            }
            if (preset == ScenarioPreset::Stop && link.nodeId == center)
                w.vehicles.setApproachSign(center, lane->id, JunctionSign::Stop);
            if (preset == ScenarioPreset::Signals && link.nodeId == center)
                w.vehicles.setSignalGroup(center, lane->id, std::abs(t.x) >= std::abs(t.y) ? 0 : 1);
            if (preset == ScenarioPreset::Roundabout || preset == ScenarioPreset::MultilaneRoundabout)
            {
                const bool entering = terminal(lane->startNodeId);
                w.vehicles.setApproachPriority(link.nodeId, lane->id, entering ? ApproachPriority::Yield : ApproachPriority::Priority);
                if (entering)
                    w.vehicles.setApproachSign(link.nodeId, lane->id, JunctionSign::Yield);
            }
        }
        if (preset == ScenarioPreset::Roundabout)
            for (const auto& link: w.lanes.connections())
                if (w.vehicles.registerRoundabout(link.nodeId, w.lanes))
                    break;
        // Ensure every explicitly assigned destination is actually reachable.
        LaneGraph graph;
        graph.rebuild(w.lanes);
        for (const auto& sp: w.demand.spawners())
        {
            bool reachable = false;
            for (const auto& rec: w.demand.receivers())
                if ((sp.destination == 0 || sp.destination == rec.endpoint.id) && findTrafficRoute(graph, w.lanes, sp.endpoint, rec.endpoint))
                {
                    reachable = true;
                    break;
                }
            if (!reachable)
            {
                error = "Preset has an unreachable spawner; inspect connection geometry";
                return false;
            }
        }
        return true;
    }
}
