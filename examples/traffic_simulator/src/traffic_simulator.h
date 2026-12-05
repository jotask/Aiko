#pragma once

#include "editor/lane_connection_editor.h"
#include "editor/road_editor.h"
#include "editor/sandbox_editor.h"
#include "editor/traffic_editor_workspace.h"
#include "editor/traffic_endpoint_editor.h"
#include "lane/lane_network.h"
#include "navigation/route_inspector.h"
#include "rendering/traffic_render_cache.h"
#include "road/road_layout.h"
#include "road/road_network.h"
#include "road/road_renderer.h"
#include "simulation/simulation_clock.h"
#include "traffic/traffic_manager.h"
#include "vehicle/vehicle_renderer.h"

#include <layers/layer.h>

#include <aiko_includes.h>
#include <chrono>
#include <cstdint>
#include <tuple>

namespace ts
{

    class TrafficSimulator : public aiko::Layer
    {
    protected:
        virtual void init() override;
        virtual void update() override;
        virtual void render() override;

    private:
        void rebuildNetworksIfNeeded();
        void processSandboxAction();
        SandboxEditor m_sandbox;
        TrafficEditorWorkspace m_workspace;
        ScenarioPreset m_activePreset = ScenarioPreset::Empty;
        std::string m_loadedScenario;
        TrafficStatistics m_statistics;

        bool m_networksInitialized           = false;
        std::uint64_t m_builtRoadRevision    = 0;
        std::uint64_t m_builtTrafficRevision = 0;
        float m_builtCornerRadius            = 0.0f;
        LaneConnectionSettings m_builtConnectionSettings{};

        std::uint64_t m_layoutBuildCount = 0;
        std::uint64_t m_laneBuildCount   = 0;

        aiko::CameraComponent* m_camera = nullptr;

        // Keyed by actual layout/lane generation counts and visibility settings.
        CachedPrimitiveMesh<std::tuple<std::uint64_t, bool, bool, bool>> m_roadMesh;
        CachedPrimitiveMesh<std::uint64_t> m_laneMesh;
        CachedPrimitiveMesh<std::uint64_t> m_connectionMesh;
        CachedPrimitiveMesh<std::tuple<bool, float, float, std::uint32_t, bool>> m_gridMesh;
        DynamicPrimitiveMesh m_editorMesh;
        DynamicPrimitiveMesh m_connectionEditorMesh;
        DynamicPrimitiveMesh m_routeMesh;
        DynamicPrimitiveMesh m_vehicleMesh;
        DynamicPrimitiveMesh m_endpointMesh;

        RoadNetwork m_network;
        RoadLayout m_layout;
        LaneNetwork m_laneNetwork;
        VehicleSystem m_vehicles;
        TrafficDemandSystem m_demand;
        TrafficEndpointEditor m_endpointEditor;
        SimulationClock m_simulationClock;
        bool m_simulationPaused = false;
        float m_simulationSpeed = 1.0f;
        std::chrono::steady_clock::time_point m_lastSimulationUpdate{};
        RouteInspector m_routeInspector;
        RoadEditor m_editor;
        TrafficManager m_trafficManager;
        LaneConnectionEditor m_laneConnectionEditor;
    };

}
