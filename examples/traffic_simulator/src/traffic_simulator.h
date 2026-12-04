#pragma once

#include "editor/traffic_endpoint_editor.h"
#include "vehicle/vehicle_renderer.h"
#include <chrono>

#include "editor/lane_connection_editor.h"
#include "editor/road_editor.h"
#include "lane/lane_network.h"
#include "navigation/route_inspector.h"
#include "road/road_layout.h"
#include "road/road_network.h"
#include "road/road_renderer.h"
#include "traffic/traffic_manager.h"

#include <layers/layer.h>

#include <aiko_includes.h>
#include <cstdint>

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

        bool m_networksInitialized           = false;
        std::uint64_t m_builtRoadRevision    = 0;
        std::uint64_t m_builtTrafficRevision = 0;
        float m_builtCornerRadius            = 0.0f;
        LaneConnectionSettings m_builtConnectionSettings{};

        std::uint64_t m_layoutBuildCount = 0;
        std::uint64_t m_laneBuildCount   = 0;

        aiko::CameraComponent* m_camera = nullptr;

        RoadNetwork m_network;
        RoadLayout m_layout;
        LaneNetwork m_laneNetwork;
        VehicleSystem m_vehicles;
        TrafficDemandSystem m_demand;
        TrafficEndpointEditor m_endpointEditor;
        bool m_simulationPaused = false;
        float m_simulationSpeed = 1.0f;
        std::chrono::steady_clock::time_point m_lastSimulationUpdate{};
        RouteInspector m_routeInspector;
        RoadEditor m_editor;
        TrafficManager m_trafficManager;
        LaneConnectionEditor m_laneConnectionEditor;
    };

}
