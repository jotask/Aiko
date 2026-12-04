#include "traffic_simulator.h"

#include "lane/lane_network_builder.h"
#include "lane/lane_renderer.h"
#include "layers/contexts/render_context.h"
#include "layers/contexts/scene_context.h"
#include "models/mesh_factory.h"
#include "road/road_layout_builder.h"

#include <components/camera_component.h>
#include <components/mesh_component.h>

#include <imgui.h>

namespace ts
{

    void TrafficSimulator::init()
    {

        scene().clearColor() = aiko::BLACK;

        m_camera                       = scene().createCamera(aiko::camera::CameraController::Static, aiko::Camera::CameraType::Orthographic);
        m_camera->getCamera().position = {0.0f, 0.0f, 50.0f};
        m_camera->getCamera().target   = {0.0f, 0.0f, 0.0f};

        NodeId a = m_network.addNode({-20.0f, 0.0f});
        NodeId b = m_network.addNode({0.0f, 0.0f});
        NodeId c = m_network.addNode({20.0f, 0.0f});
        NodeId d = m_network.addNode({0.0f, 20.0f});
        NodeId e = m_network.addNode({14.0f, -12.0f});

        m_network.addSegment(a, b, {.forwardLaneCount = 1, .backwardLaneCount = 1});
        m_network.addSegment(b, c, {.forwardLaneCount = 2, .backwardLaneCount = 2});
        m_network.addSegment(b, d, {.forwardLaneCount = 1, .backwardLaneCount = 0});
        m_network.addSegment(c, e, {.forwardLaneCount = 1, .backwardLaneCount = 1});
    }

    void TrafficSimulator::update()
    {
        rebuildNetworksIfNeeded();
        const auto viewportSize = renderer().getRenderSize();

        auto& camera = m_camera->getCamera();

        // The road editor continues to handle camera navigation.
        m_editor.update(input(), m_network, m_trafficManager, m_layout, camera, viewportSize);

        const auto& settings = m_editor.settings();

        if (settings.mode == RoadEditorMode::LaneConnections)
        {
            rebuildNetworksIfNeeded();
            m_laneConnectionEditor.update(input(), m_network, m_layout, m_laneNetwork, m_trafficManager, settings.laneConnectionSettings, camera, viewportSize);
        }
        else
        {
            m_laneConnectionEditor.clearSelection();
        }

        rebuildNetworksIfNeeded();
        m_endpointEditor.update(input(), camera, viewportSize, settings.mode, m_laneNetwork, m_demand);
        const auto now = std::chrono::steady_clock::now();
        const float elapsed = m_lastSimulationUpdate == std::chrono::steady_clock::time_point{} ? 0.0f :
            std::chrono::duration<float>(now - m_lastSimulationUpdate).count();
        m_lastSimulationUpdate = now;
        if (!m_simulationPaused)
        {
            const float dt = std::clamp(elapsed, 0.0f, 0.1f) * m_simulationSpeed;
            m_vehicles.update(dt, m_laneNetwork, [&](TrafficEndpointId id) { m_demand.received(id); });
            m_demand.update(dt, m_laneNetwork, m_vehicles);
        }
    }

    void TrafficSimulator::rebuildNetworksIfNeeded()
    {
        const auto& settings   = m_editor.settings();
        const bool layoutDirty = !m_networksInitialized || m_builtRoadRevision != m_network.revision() || m_builtCornerRadius != settings.junctionCornerRadius;

        if (layoutDirty)
        {
            m_trafficManager.pruneInvalidConnections(m_network);
            m_layout            = RoadLayoutBuilder::build(m_network, m_network.junctionCornerRadius());
            m_builtRoadRevision = m_network.revision();
            m_builtCornerRadius = settings.junctionCornerRadius;
            ++m_layoutBuildCount;
        }

        const bool lanesDirty = layoutDirty || m_builtTrafficRevision != m_trafficManager.revision() || m_builtConnectionSettings != settings.laneConnectionSettings;

        if (lanesDirty)
        {
            m_laneNetwork = LaneNetworkBuilder::build(m_layout, settings.laneConnectionSettings, m_trafficManager);
            // Building initializes previously unseen junctions, which changes the manager revision.
            m_builtTrafficRevision    = m_trafficManager.revision();
            m_builtConnectionSettings = settings.laneConnectionSettings;
            ++m_laneBuildCount;
            m_demand.networkChanged(m_laneNetwork, m_vehicles);
            m_routeInspector.networkChanged(m_laneNetwork);
        }

        m_networksInitialized = true;
    }

    void TrafficSimulator::render()
    {
        const auto& settings = m_editor.settings();

        rebuildNetworksIfNeeded();

        const bool editingConnections = settings.mode == RoadEditorMode::LaneConnections;

        m_editor.renderGrid(renderer());

        // Reduce visual clutter while editing lane connections.
        RoadRenderSettings roadRenderSettings = settings.renderSettings;

        if (editingConnections)
        {
            roadRenderSettings.showDirectionArrows = false;
            roadRenderSettings.showNodes           = false;
        }

        RoadRenderer::render(renderer(), m_network, m_layout, roadRenderSettings);

        if (editingConnections)
        {
            // Only render connections at the selected junction.
            m_laneConnectionEditor.render(renderer(), m_network, m_layout, m_laneNetwork, m_trafficManager, settings.laneConnectionSettings);
        }
        else
        {
            m_editor.render(renderer(), m_network, m_layout);

            if (settings.showLaneNetwork)
            {
                LaneRenderer::render(renderer(), m_laneNetwork);
            }

            if (settings.showLaneConnections)
            {
                LaneRenderer::renderConnections(renderer(), m_laneNetwork);
            }
        }

        if (!editingConnections)
        {
            m_routeInspector.render(renderer(), m_laneNetwork);
            m_routeInspector.renderImgui();
        }

        if (!editingConnections)
        {
            VehicleRenderer::render(renderer(), m_vehicles, m_laneNetwork);
            m_endpointEditor.render(renderer(), m_laneNetwork, m_demand, settings.mode);
            m_endpointEditor.renderImgui(m_demand, m_vehicles, m_laneNetwork, m_simulationPaused, m_simulationSpeed);
        }

        m_editor.renderImgui(m_network);

        // Editing can represent asphalt even when a lane is not drivable.
        std::size_t expectedLanes = 0;
        for (const auto& segment: m_layout.segments)
        {
            expectedLanes += segment.profile.laneCount();
        }

        if (editingConnections)
        {
            m_laneConnectionEditor.renderImgui(m_laneNetwork, m_trafficManager);
        }
    }

}
