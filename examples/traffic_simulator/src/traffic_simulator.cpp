#include "traffic_simulator.h"

#include "lane/lane_network_builder.h"
#include "lane/lane_renderer.h"
#include "layers/contexts/render_context.h"
#include "layers/contexts/scene_context.h"
#include "models/mesh_factory.h"
#include "road/road_layout_builder.h"

#include "road/demo_road_network.h"
#include "demand/demo_traffic_demand.h"
#include <components/camera_component.h>
#include <components/mesh_component.h>

#include <imgui.h>
#include <utility>

namespace ts
{

    void TrafficSimulator::init()
    {

        scene().clearColor() = aiko::BLACK;

        m_camera                       = scene().createCamera(aiko::camera::CameraController::Static, aiko::Camera::CameraType::Orthographic);
        m_camera->getCamera().position = {0.0f, 0.0f, 120.0f};
        m_camera->getCamera().target   = {0.0f, 0.0f, 0.0f};

        m_sandbox.pending=SandboxAction::Preset;
        processSandboxAction();
    }

    void TrafficSimulator::processSandboxAction()
    {
        const auto action=std::exchange(m_sandbox.pending,SandboxAction::None);
        if (action==SandboxAction::None) return;
        if (action==SandboxAction::RestartTraffic)
        {
            m_vehicles.restartScenarioTraffic();
            m_demand.restartScenarioTraffic();
            m_statistics=TrafficStatistics{};
            m_simulationClock=SimulationClock{};
            
            m_lastSimulationUpdate={};
            m_sandbox.clearSelection();
            m_sandbox.status="Traffic restarted; current network and controls retained";
            return;
        }
        std::string error;
        if (action==SandboxAction::Save)
        {
            const bool ok=ScenarioPersistence::save(m_sandbox.path(),m_network,m_trafficManager,m_laneNetwork,m_demand,m_vehicles,m_editor.settings().laneConnectionSettings,error);
            m_sandbox.status=ok?"Scenario definition saved":error;
            return;
        }
        ScenarioWorld next;
        const auto preset=action==SandboxAction::Preset?static_cast<ScenarioPreset>(m_sandbox.selectedPreset):m_activePreset;
        const std::string file=action==SandboxAction::Load?m_sandbox.path():action==SandboxAction::Reset?m_loadedScenario:std::string{};
        if (action==SandboxAction::Load && file.empty()) { m_sandbox.status="Enter a scenario path"; return; }
        const bool ok=file.empty()?buildScenario(preset,next,error):ScenarioPersistence::load(file,next,error);
        if (!ok) { m_sandbox.status=error; return; }
        m_activePreset=preset; m_loadedScenario=file;
        m_network=std::move(next.roads);
        m_trafficManager=std::move(next.traffic);
        m_laneNetwork=std::move(next.lanes);
        m_vehicles=std::move(next.vehicles);
        m_demand=std::move(next.demand);
        
        m_camera->getCamera().position={0.0f,0.0f,160.0f};
        m_camera->getCamera().target={0.0f,0.0f,0.0f};
        m_editor.resetForScenario(next.connectionSettings,m_network.junctionCornerRadius());
        m_laneConnectionEditor.clearSelection();
        m_routeInspector=RouteInspector{};
        m_endpointEditor.clearSelection();
        m_sandbox.clearSelection();
        m_statistics=TrafficStatistics{};
        m_simulationClock=SimulationClock{};
        
        
        m_lastSimulationUpdate={};
        // Force new cache generations; never reset generation counters.
        m_networksInitialized=false;
        rebuildNetworksIfNeeded();
        m_sandbox.status=file.empty()?std::string("Loaded: ")+ScenarioNames[static_cast<int>(preset)]:"Loaded saved scenario definition";
    }

    void TrafficSimulator::update()
    {
        processSandboxAction();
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
        m_sandbox.update(input(),camera,viewportSize,settings.mode,m_network,m_laneNetwork,m_vehicles);
        const auto now = std::chrono::steady_clock::now();
        const double elapsed = m_lastSimulationUpdate == std::chrono::steady_clock::time_point{} ? 0.0 :
            std::chrono::duration<double>(now - m_lastSimulationUpdate).count();
        m_lastSimulationUpdate = now;
        m_simulationClock.advance(elapsed, m_simulationPaused, m_simulationSpeed, [&](float dt)
        {
            m_vehicles.update(dt,m_laneNetwork,[&](TrafficEndpointId id,VehicleType type){m_demand.received(id,type);});
            m_demand.update(dt, m_laneNetwork, m_vehicles);
            m_statistics.tick(dt,m_vehicles,m_demand);
        });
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
            auto nextLaneNetwork = LaneNetworkBuilder::build(m_layout, settings.laneConnectionSettings, m_trafficManager);
            // Building initializes previously unseen junctions, which changes the manager revision.
            m_builtTrafficRevision    = m_trafficManager.revision();
            m_builtConnectionSettings = settings.laneConnectionSettings;
            ++m_laneBuildCount;
            m_demand.networkChanged(m_laneNetwork, nextLaneNetwork, m_vehicles, m_network.pendingSplits());
            m_laneNetwork = std::move(nextLaneNetwork);
            m_network.clearPendingSplits();
            m_routeInspector.networkChanged(m_laneNetwork);
        }

        m_networksInitialized = true;
    }

    void TrafficSimulator::render()
    {
        const auto& settings = m_editor.settings();

        rebuildNetworksIfNeeded();

        const bool editingConnections = settings.mode == RoadEditorMode::LaneConnections;

        m_gridMesh.render(renderer(), std::make_tuple(settings.showGrid, settings.gridSize, settings.gridExtent, settings.majorGridInterval, settings.showGridAxes), [&]()
        {
            m_editor.renderGrid(renderer());
        });

        // Reduce visual clutter while editing lane connections.
        RoadRenderSettings roadRenderSettings = settings.renderSettings;

        if (editingConnections)
        {
            roadRenderSettings.showDirectionArrows = false;
            roadRenderSettings.showNodes           = false;
        }

        m_roadMesh.render(renderer(), std::make_tuple(m_layoutBuildCount, roadRenderSettings.showLaneMarkings, roadRenderSettings.showDirectionArrows, roadRenderSettings.showNodes), [&]()
        {
            RoadRenderer::render(renderer(), m_network, m_layout, roadRenderSettings);
        });

        if (editingConnections)
        {
            // Only render connections at the selected junction.
            m_connectionEditorMesh.render(renderer(), [&]()
            {
                m_laneConnectionEditor.render(renderer(), m_network, m_layout, m_laneNetwork, m_trafficManager, settings.laneConnectionSettings);
            });
        }
        else
        {
            m_editorMesh.render(renderer(), [&]()
            {
                m_editor.render(renderer(), m_network, m_layout);
            });

            if (settings.showLaneNetwork)
            {
                m_laneMesh.render(renderer(), m_laneBuildCount, [&]()
                {
                    LaneRenderer::render(renderer(), m_laneNetwork);
                });
            }

            if (settings.showLaneConnections)
            {
                m_connectionMesh.render(renderer(), m_laneBuildCount, [&]()
                {
                    LaneRenderer::renderConnections(renderer(), m_laneNetwork);
                });
            }
        }

        if (!editingConnections && m_workspace.showRoute()) { m_routeMesh.render(renderer(), [&]()
            {
                m_routeInspector.render(renderer(), m_laneNetwork);
            });
            
        }

        if (m_workspace.showVehicles() || (settings.mode==RoadEditorMode::SandboxTools && m_sandbox.tool()==SandboxTool::InspectVehicle)) { m_vehicleMesh.render(renderer(), [&]()
            {
                VehicleRenderer::render(renderer(),m_vehicles,m_laneNetwork); });
        }
        {
            m_endpointMesh.render(renderer(),[&]()
            {
                if (m_workspace.showWorldOverlays() || settings.mode==RoadEditorMode::PlaceSpawner || settings.mode==RoadEditorMode::PlaceReceiver)
                    m_endpointEditor.render(renderer(),m_laneNetwork,m_demand,settings.mode,m_vehicles);
                m_sandbox.render(renderer(),m_network,m_layout,m_laneNetwork,m_vehicles);
            });
            
        }

        m_workspace.render(m_editor,m_laneConnectionEditor,m_endpointEditor,m_sandbox,
            m_routeInspector,m_network,m_trafficManager,m_laneNetwork,m_demand,m_vehicles,
            m_statistics,m_simulationClock,m_simulationPaused,m_simulationSpeed);
    }

}
