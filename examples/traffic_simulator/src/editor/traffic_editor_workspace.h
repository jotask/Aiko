#pragma once

#include "diagnostics/traffic_statistics.h"
#include "editor/lane_connection_editor.h"
#include "editor/policy_experiment_editor.h"
#include "editor/road_editor.h"
#include "editor/sandbox_editor.h"
#include "editor/traffic_endpoint_editor.h"
#include "navigation/route_inspector.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <imgui.h>
#include <initializer_list>

namespace ts
{
    // The world is currently rendered directly to the main framebuffer, not
    // to an editor-owned texture. These panels leave the central scene exposed
    // without changing the engine's viewport, mouse projection or render path.
    // No docking or multi-viewport extension is required.
    class TrafficEditorWorkspace
    {
    public:
        bool showVehicles() const
        {
            return m_showVehicles;
        }
        bool showRoute() const
        {
            return m_showRoute;
        }
        bool showWorldOverlays() const
        {
            return m_showWorldOverlays;
        }

        void render(RoadEditor& roads, LaneConnectionEditor& connections, TrafficEndpointEditor& endpoints, SandboxEditor& sandbox, RouteInspector& route, RoadNetwork& network, TrafficManager& traffic, const LaneNetwork& lanes, TrafficDemandSystem& demand, VehicleSystem& vehicles, const TrafficStatistics& statistics, SimulationClock& clock, bool& paused, float& speed)
        {
            m_experiment.tick();
            // Local style only. Do not modify the global Aiko ImGui style.
            ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 3.0f);
            ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 9));
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(7, 6));
            ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(.075f, .088f, .105f, .98f));
            ImGui::PushStyleColor(ImGuiCol_Header, ImVec4(.13f, .23f, .31f, 1));
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ImVec4(.17f, .31f, .42f, 1));
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.13f, .18f, .24f, 1));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(.20f, .32f, .42f, 1));
            const auto* vp      = ImGui::GetMainViewport();
            const ImVec2 origin = vp->WorkPos;
            const float width = std::max(1.0f, vp->WorkSize.x), height = std::max(1.0f, vp->WorkSize.y);
            const float top    = std::min(height * .42f, ImGui::GetFrameHeightWithSpacing() * 2.0f + 24.0f);
            const float bottom = m_statusVisible ? std::min(height * .15f, ImGui::GetTextLineHeightWithSpacing() * (width < 900 ? 2 : 1) + 18.0f) : 0.0f;
            const float left   = m_toolsVisible ? std::min(190.0f, width * .21f) : 0.0f;
            const float right  = m_inspectorVisible ? std::min(m_inspectorWidth, width * .42f) : 0.0f;
            const float middle = std::max(1.0f, height - top - bottom);

            place(origin.x, origin.y, width, top);
            if (ImGui::Begin("##TrafficWorkspaceToolbar", nullptr, Flags | ImGuiWindowFlags_MenuBar))
            {
                if (ImGui::BeginMenuBar())
                {
                    ImGui::TextColored(ImVec4(.30f, .84f, .92f, 1), "AIKO / TRAFFIC");
                    if (ImGui::BeginMenu("File"))
                    {
                        if (ImGui::MenuItem("New empty sandbox"))
                        {
                            sandbox.selectedPreset = static_cast<int>(ScenarioPreset::Empty);
                            sandbox.requestAction(SandboxAction::Preset);
                        }
                        if (ImGui::MenuItem("Scenarios / open / save..."))
                            focus(Tab::Scenario);
                        if (ImGui::MenuItem("Save scenario"))
                            sandbox.requestAction(SandboxAction::Save);
                        if (ImGui::MenuItem("Reset current scenario"))
                            sandbox.requestAction(SandboxAction::Reset);
                        ImGui::EndMenu();
                    }
                    if (ImGui::BeginMenu("Simulation"))
                    {
                        if (ImGui::MenuItem(paused ? "Resume" : "Pause"))
                            paused = !paused;
                        if (ImGui::MenuItem("Step one tick", nullptr, false, paused))
                            clock.requestStep();
                        if (ImGui::MenuItem("Restart traffic..."))
                            sandbox.requestAction(SandboxAction::RestartTraffic);
                        if (ImGui::MenuItem("Driving settings"))
                            focus(Tab::Settings);
                        ImGui::EndMenu();
                    }
                    if (ImGui::BeginMenu("View"))
                    {
                        ImGui::MenuItem("Tools panel", nullptr, &m_toolsVisible);
                        ImGui::MenuItem("Inspector panel", nullptr, &m_inspectorVisible);
                        ImGui::MenuItem("Status bar", nullptr, &m_statusVisible);
                        ImGui::Separator();
                        ImGui::MenuItem("Vehicles", nullptr, &m_showVehicles);
                        ImGui::MenuItem("Route preview", nullptr, &m_showRoute);
                        ImGui::MenuItem("World overlays", nullptr, &m_showWorldOverlays);
                        if (ImGui::MenuItem("Display settings"))
                            focus(Tab::Settings);
                        if (ImGui::MenuItem("Restore panels"))
                        {
                            m_toolsVisible = m_inspectorVisible = m_statusVisible = true;
                            m_inspectorWidth                                      = 390;
                        }
                        ImGui::EndMenu();
                    }
                    if (ImGui::BeginMenu("Tools"))
                    {
                        if (ImGui::MenuItem("Road selection"))
                            activate(roads, sandbox, RoadEditorMode::Select);
                        if (ImGui::MenuItem("Build road"))
                            activate(roads, sandbox, RoadEditorMode::CreateRoad);
                        if (ImGui::MenuItem("Delete road"))
                            activate(roads, sandbox, RoadEditorMode::Delete);
                        if (ImGui::MenuItem("Lane connections"))
                            activate(roads, sandbox, RoadEditorMode::LaneConnections);
                        if (ImGui::MenuItem("Junction controls"))
                            activate(roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectJunction);
                        if (ImGui::MenuItem("Vehicle inspector"))
                            activate(roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectVehicle);
                        if (ImGui::MenuItem("Place source"))
                            activate(roads, sandbox, RoadEditorMode::PlaceSpawner);
                        if (ImGui::MenuItem("Place destination"))
                            activate(roads, sandbox, RoadEditorMode::PlaceReceiver);
                        if (ImGui::MenuItem("Route inspector"))
                            focus(Tab::Route);
                        if (ImGui::MenuItem("Traffic audit"))
                            focus(Tab::Audit);
                        ImGui::EndMenu();
                    }
                    ImGui::EndMenuBar();
                }
                const ImVec4 run = paused ? ImVec4(.95f, .73f, .28f, 1) : ImVec4(.32f, .88f, .57f, 1);
                ImGui::TextColored(run, "%s", paused ? "PAUSED" : "RUNNING");
                ImGui::SameLine();
                if (ImGui::Button(paused ? "Play" : "Pause", ImVec2(70, 0)))
                    paused = !paused;
                ImGui::SameLine();
                ImGui::BeginDisabled(!paused);
                if (ImGui::Button("Step"))
                    clock.requestStep();
                ImGui::EndDisabled();
                ImGui::SameLine();
                if (ImGui::Button("Restart..."))
                    sandbox.requestAction(SandboxAction::RestartTraffic);
                ImGui::SameLine();
                ImGui::SetNextItemWidth(width < 750 ? 85 : 125);
                ImGui::SliderFloat("##PlaybackSpeed", &speed, .25f, 4.0f, "%.2fx", ImGuiSliderFlags_AlwaysClamp);
                if (width >= 750)
                {
                    for (float value: {.5f, 1.0f, 2.0f, 4.0f})
                    {
                        ImGui::SameLine();
                        ImGui::PushID(static_cast<int>(value * 10));
                        const char* text = value == .5f ? "0.5x" : value == 1 ? "1x" : value == 2 ? "2x" : "4x";
                        if (ImGui::SmallButton(text))
                            speed = value;
                        ImGui::PopID();
                    }
                }
                if (width >= 1050)
                {
                    ImGui::SameLine();
                    ImGui::TextDisabled("|  %.1f s   /   %zu vehicles", clock.simulatedSeconds(), vehicles.vehicles().size());
                }
                sandbox.renderConfirmation(); // always in the same ImGui ID scope
            }
            ImGui::End();

            if (m_toolsVisible)
            {
                place(origin.x, origin.y + top, left, middle);
                if (ImGui::Begin("##TrafficWorkspaceTools", nullptr, Flags))
                {
                    ImGui::SeparatorText("BUILD");
                    toolButton("Select / move", roads, sandbox, RoadEditorMode::Select);
                    toolButton("Draw road", roads, sandbox, RoadEditorMode::CreateRoad);
                    toolButton("Delete", roads, sandbox, RoadEditorMode::Delete);
                    toolButton("Lane connections", roads, sandbox, RoadEditorMode::LaneConnections);
                    ImGui::SeparatorText("TRAFFIC");
                    toolButton("Junction controls", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectJunction);
                    toolButton("Place STOP", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::Stop);
                    toolButton("Place yield", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::Yield);
                    toolButton("Set priority", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::Priority);
                    toolButton("Traffic lights", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::Signals);
                    toolButton("Clear sign / priority", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::ClearApproach);
                    toolButton("Disable lights", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::ClearSignals);
                    ImGui::SeparatorText("DEMAND");
                    toolButton("Place source", roads, sandbox, RoadEditorMode::PlaceSpawner);
                    toolButton("Place destination", roads, sandbox, RoadEditorMode::PlaceReceiver);
                    ImGui::SeparatorText("CITY");
                    toolButton("Place building", roads, sandbox, RoadEditorMode::PlaceBuilding);
                    ImGui::SeparatorText("ANALYSIS");
                    toolButton("Inspect vehicle", roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectVehicle);
                    if (ImGui::Button("Route inspector", ImVec2(-1, 0)))
                        focus(Tab::Route);
                    if (ImGui::Button("Traffic audit", ImVec2(-1, 0)))
                        focus(Tab::Audit);
                    if (ImGui::Button("Settings", ImVec2(-1, 0)))
                        focus(Tab::Settings);
                    if (ImGui::Button("Scenarios", ImVec2(-1, 0)))
                        focus(Tab::Scenario);
                    ImGui::Separator();
                    ImGui::TextWrapped("Middle mouse: pan\nWheel: zoom\nLeft click: active tool");
                }
                ImGui::End();
            }
            if (m_inspectorVisible)
            {
                place(origin.x + width - right, origin.y + top, right, middle);
                if (ImGui::Begin("##TrafficWorkspaceInspector", nullptr, Flags))
                {
                    ImGui::TextColored(ImVec4(.30f, .84f, .92f, 1), "INSPECTOR");
                    ImGui::Separator();
                    if (ImGui::BeginTabBar("WorkspaceTabs", ImGuiTabBarFlags_FittingPolicyScroll))
                    {
                        const auto wanted = m_requestedTab;
                        // Consume a focus request only once the tab bar exists.
                        m_requestedTab      = Tab::None;
                        const auto tabFlags = [&](Tab t) { return wanted == t ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None; };
                        ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x * .49f);
                        if (ImGui::BeginTabItem("Context", nullptr, tabFlags(Tab::Context)))
                        {
                            contextPanel(roads, connections, endpoints, sandbox, network, traffic, lanes, demand, vehicles);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Demand", nullptr, tabFlags(Tab::Demand)))
                        {
                            endpoints.renderDemandPanel(demand, vehicles, lanes);
                            ImGui::EndTabItem();
                        }
                        if(ImGui::BeginTabItem("City"))
                        {
                            endpoints.renderCityPanel(demand,lanes);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Settings", nullptr, tabFlags(Tab::Settings)))
                        {
                            if (ImGui::CollapsingHeader("Driving models", ImGuiTreeNodeFlags_DefaultOpen))
                            {
                                endpoints.renderDrivingPanel(vehicles);
                                CitySettingsEditor::render(vehicles, demand);
                            }
                            if (ImGui::CollapsingHeader("World display", ImGuiTreeNodeFlags_DefaultOpen))
                            {
                                ImGui::Checkbox("Vehicles", &m_showVehicles);
                                ImGui::Checkbox("Route preview", &m_showRoute);
                                ImGui::Checkbox("World overlays", &m_showWorldOverlays);
                                endpoints.renderOverlayPanel();
                                roads.renderViewPanel();
                            }
                            if (ImGui::CollapsingHeader("Network settings"))
                            {
                                ImGui::TextWrapped("Geometry or connection edits rebuild affected paths. Existing trips may be reconciled or cancelled; playback continues.");
                                roads.renderNetworkPanel(network);
                            }
                            if (ImGui::CollapsingHeader("Workspace"))
                                ImGui::SliderFloat("Inspector width", &m_inspectorWidth, 300, 620, "%.0f px");
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Route", nullptr, tabFlags(Tab::Route)))
                        {
                            route.renderPanel();
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Audit", nullptr, tabFlags(Tab::Audit)))
                        {
                            sandbox.renderAuditPanel(statistics, demand);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Experiments"))
                        {
                            m_experiment.render(network, traffic, lanes, demand, vehicles, roads.settings().laneConnectionSettings);
                            ImGui::EndTabItem();
                        }
                        if (ImGui::BeginTabItem("Scenario", nullptr, tabFlags(Tab::Scenario)))
                        {
                            sandbox.renderScenarioPanel();
                            ImGui::EndTabItem();
                        }
                        ImGui::PopItemWidth();
                        ImGui::EndTabBar();
                    }
                }
                ImGui::End();
            }
            if (m_statusVisible)
            {
                place(origin.x, origin.y + height - bottom, width, bottom);
                if (ImGui::Begin("##TrafficWorkspaceStatus", nullptr, Flags))
                {
                    const auto& s = statistics.latest();
                    ImGui::Text("%.1f FPS  |  %.1f s  |  tick %llu  |  %.2fx  |  %zu active / %zu stopped", ImGui::GetIO().Framerate, clock.simulatedSeconds(), static_cast<unsigned long long>(clock.ticks()), speed, vehicles.vehicles().size(), s.stopped);
                    if (width >= 900)
                        ImGui::SameLine();
                    ImGui::TextDisabled("|  %.1f km/h  |  %llu arrived  |  %zu roads  |  %zu lanes", s.meanKmh, static_cast<unsigned long long>(demand.totalArrived()), network.segments().size(), lanes.lanes().size());
                    if (width >= 1350)
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("|  dropped %.2f s", clock.droppedSeconds());
                    }
                }
                ImGui::End();
            }
            ImGui::PopStyleColor(5);
            ImGui::PopStyleVar(4);
        }

    private:
        enum class Tab
        {
            None,
            Context,
            Demand,
            Settings,
            Route,
            Audit,
            Scenario
        };
        static constexpr ImGuiWindowFlags Flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus;
        static void place(float x, float y, float w, float h)
        {
            ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
            ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, w), std::max(1.0f, h)), ImGuiCond_Always);
        }
        void focus(Tab t)
        {
            m_inspectorVisible = true;
            m_requestedTab     = t;
        }
        void activate(RoadEditor& roads, SandboxEditor& sandbox, RoadEditorMode mode, SandboxTool tool = SandboxTool::InspectVehicle)
        {
            roads.setMode(mode);
            if (mode == RoadEditorMode::SandboxTools)
                sandbox.setTool(tool);
            focus(Tab::Context);
        }
        void toolButton(const char* label, RoadEditor& roads, SandboxEditor& sandbox, RoadEditorMode mode, SandboxTool tool = SandboxTool::InspectVehicle)
        {
            const bool active = roads.settings().mode == mode && (mode != RoadEditorMode::SandboxTools || sandbox.tool() == tool);
            if (active)
                ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(.10f, .40f, .48f, 1));
            if (ImGui::Button(label, ImVec2(-1, 0)))
                activate(roads, sandbox, mode, tool);
            if (active)
                ImGui::PopStyleColor();
        }
        void contextPanel(RoadEditor& roads, LaneConnectionEditor& connections, TrafficEndpointEditor& endpoints, SandboxEditor& sandbox, RoadNetwork& network, TrafficManager& traffic, const LaneNetwork& lanes, TrafficDemandSystem& demand, VehicleSystem& vehicles)
        {
            switch (roads.settings().mode)
            {
                case RoadEditorMode::Select:
                    ImGui::SeparatorText("Road selection");
                    if (network.getNode(roads.selectedNode()) && ImGui::Button("Configure selected junction"))
                    {
                        sandbox.selectJunction(roads.selectedNode());
                        activate(roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectJunction);
                    }
                    roads.renderSelectionPanel(network);
                    break;
                case RoadEditorMode::CreateRoad:
                    ImGui::SeparatorText("Road construction");
                    roads.renderConstructionPanel(network);
                    break;
                case RoadEditorMode::Delete:
                    ImGui::TextWrapped("Click a road or node to remove it. Connected roads and affected trips may be removed.");
                    break;
                case RoadEditorMode::LaneConnections:
                    ImGui::SeparatorText("Lane connections");
                    if (connections.selectedJunction() != InvalidNodeId && ImGui::Button("Configure junction controls"))
                    {
                        sandbox.selectJunction(connections.selectedJunction());
                        activate(roads, sandbox, RoadEditorMode::SandboxTools, SandboxTool::InspectJunction);
                    }
                    connections.renderPanel(lanes, traffic);
                    break;
                case RoadEditorMode::PlaceBuilding:
                    endpoints.renderCityPanel(demand,lanes);
                    break;
                case RoadEditorMode::PlaceSpawner: case RoadEditorMode::PlaceReceiver:
                    ImGui::SeparatorText("Demand placement");
                    endpoints.renderDemandPanel(demand, vehicles, lanes);
                    break;
                case RoadEditorMode::SandboxTools:
                    if (sandbox.tool() == SandboxTool::InspectVehicle)
                    {
                        ImGui::SeparatorText("Vehicle inspector");
                        sandbox.renderVehiclePanel(vehicles, lanes, demand);
                    }
                    else
                    {
                        ImGui::SeparatorText("Junction inspector");
                        sandbox.renderJunctionPanel(lanes, vehicles);
                    }
                    break;
            }
        }
        bool m_toolsVisible = true, m_inspectorVisible = true, m_statusVisible = true;
        bool m_showVehicles = true, m_showRoute = true, m_showWorldOverlays = true;
        float m_inspectorWidth = 390.0f;
        Tab m_requestedTab     = Tab::Context;
        PolicyExperimentEditor m_experiment;
    };
}
