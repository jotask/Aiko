#pragma once
#include "diagnostics/traffic_statistics.h"
#include "road_editor.h"
#include "scenario/scenario_persistence.h"

#include <layers/contexts/input_context.h>
#include <models/camera.h>
#include <types/color.h>

#include <array>
#include <imgui.h>
#include <iterator>
#include <limits>
#include <optional>
#include <string>

namespace ts
{
    enum class SandboxAction
    {
        None,
        Preset,
        Reset,
        RestartTraffic,
        Load,
        Save
    };
    class SandboxEditor
    {
    public:
        int selectedPreset    = 0;
        SandboxAction pending = SandboxAction::None;
        std::string status    = "Build a road network or load a laboratory.";
        std::string path() const
        {
            return m_file;
        }
        void clearSelection()
        {
            m_selected.reset();
            m_hoverLane.reset();
            m_tool = 0;
        }
        void update(const aiko::InputContext& input, const aiko::Camera& camera, aiko::ivec2 viewport, RoadEditorMode mode, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            m_hoverLane.reset();
            if (m_selected && std::none_of(vehicles.vehicles().begin(), vehicles.vehicles().end(), [&](const auto& v) { return v.id == *m_selected; }))
                m_selected.reset();
            if (mode != RoadEditorMode::SandboxTools || viewport.x <= 0 || viewport.y <= 0 || ImGui::GetIO().WantCaptureMouse || input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE) || input.getMouseScrollDelta().y != 0)
                return;
            const auto mouse = input.getMouseFramebufferPosition();
            if (mouse.x < 0 || mouse.y < 0 || mouse.x >= viewport.x || mouse.y >= viewport.y)
                return;
            const bool clicked = input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT);
            float best         = 18.0f * 18.0f;
            if (m_tool == 0)
            {
                if (!clicked)
                    return;
                m_selected.reset();
                for (const auto& v: vehicles.vehicles())
                {
                    const auto p = VehicleSystem::pose(v, network);
                    if (!p)
                        continue;
                    const auto s   = RoadEditor::worldToScreen(p->position, viewport, camera);
                    const auto d   = s - mouse;
                    const float d2 = d.x * d.x + d.y * d.y;
                    if (d2 < best)
                    {
                        best       = d2;
                        m_selected = v.id;
                    }
                }
                return;
            }
            // Pick incoming lane mouths, not arbitrary segments: signs and
            // priorities affect the incoming direction, shared by its lanes.
            for (const auto& link: network.connections())
            {
                const auto* lane = network.getLane(link.id.from);
                if (!lane || lane->samples.empty())
                    continue;
                const auto p   = lane->samples.back().position;
                const auto s   = RoadEditor::worldToScreen(p, viewport, camera);
                const auto d   = s - mouse;
                const float d2 = d.x * d.x + d.y * d.y;
                if (d2 < best)
                {
                    best        = d2;
                    m_hoverLane = lane->id;
                }
            }
            if (!clicked || !m_hoverLane)
                return;
            const auto* lane = network.getLane(*m_hoverLane);
            if (!lane)
                return;
            const auto node = lane->endNodeId;
            switch (m_tool)
            {
                case 1:
                    vehicles.setApproachSign(node, lane->id, JunctionSign::Stop);
                    break;
                case 2:
                    vehicles.setApproachSign(node, lane->id, JunctionSign::Yield);
                    break;
                case 3:
                    vehicles.setApproachPriority(node, lane->id, ApproachPriority::Priority);
                    vehicles.setApproachSign(node, lane->id, JunctionSign::None);
                    break;
                case 4:
                    vehicles.setSignalEnabled(node, true);
                    break;
                case 5:
                    vehicles.setApproachSign(node, lane->id, JunctionSign::None);
                    vehicles.setApproachPriority(node, lane->id, ApproachPriority::Normal);
                    break;
                case 6:
                    vehicles.setSignalEnabled(node, false);
                    break;
                case 7:
                    vehicles.setSignalGroup(node, lane->id, 0);
                    break;
                case 8:
                    vehicles.setSignalGroup(node, lane->id, 1);
                    break;
                default:
                    break;
            }
            status = "Updated traffic control at junction " + std::to_string(node);
        }
        template<class Context>
        void render(Context& ctx, const LaneNetwork& network, const VehicleSystem& vehicles) const
        {
            constexpr aiko::Color highlight{0.25f, 0.9f, 1.0f, 1.0f};
            if (m_hoverLane)
                if (const auto* lane = network.getLane(*m_hoverLane); lane && !lane->samples.empty())
                {
                    const auto p = lane->samples.back().position;
                    ctx.drawCircle({p.x, p.y, 0.8f}, {1.4f}, 24, highlight);
                }
            if (m_selected)
                for (const auto& v: vehicles.vehicles())
                    if (v.id == *m_selected)
                        if (const auto p = VehicleSystem::pose(v, network))
                        {
                            ctx.drawCircle({p->position.x, p->position.y, 0.8f}, {v.length * 0.65f}, 24, highlight);
                            break;
                        }
        }
        void imgui(RoadEditor& roads, const VehicleSystem& vehicles, const LaneNetwork& network, const TrafficStatistics& statistics)
        {
            if (ImGui::Begin("Traffic Sandbox"))
            {
                ImGui::Combo("Scenario", &selectedPreset, ScenarioNames, static_cast<int>(std::size(ScenarioNames)));
                if (ImGui::Button("Load preset"))
                    pending = SandboxAction::Preset;
                ImGui::SameLine();
                if (ImGui::Button("Reset scenario"))
                    pending = SandboxAction::Reset;
                if (ImGui::Button("Restart traffic only"))
                    pending = SandboxAction::RestartTraffic;
                ImGui::TextWrapped("Load/reset replaces the world. Restart traffic retains roads and controls; all restart actions pause simulation.");
                ImGui::InputText("Scenario file", m_file, sizeof(m_file));
                if (ImGui::Button("Save definition"))
                    pending = SandboxAction::Save;
                ImGui::SameLine();
                if (ImGui::Button("Load definition"))
                    pending = SandboxAction::Load;
                ImGui::TextWrapped("%s", status.c_str());
                ImGui::SeparatorText("World tools");
                const char* tools[] = {"Inspect vehicle", "Place STOP", "Place yield", "Set priority", "Enable traffic lights", "Clear approach sign/priority", "Disable traffic lights", "Assign phase A", "Assign phase B"};
                if (ImGui::Combo("Tool", &m_tool, tools, static_cast<int>(std::size(tools))))
                    roads.setMode(RoadEditorMode::SandboxTools);
                if (ImGui::Button("Activate sandbox tool"))
                    roads.setMode(RoadEditorMode::SandboxTools);
                ImGui::SameLine();
                if (ImGui::Button("Road editing"))
                    roads.setMode(RoadEditorMode::Select);
                ImGui::TextWrapped("Click a vehicle or an incoming lane mouth. Configure timings in Traffic Demand. Signals override signs.");
                ImGui::SeparatorText("Audit (one-second samples)");
                const auto& s = statistics.latest();
                ImGui::Text("Active: %zu | Stopped: %zu | Inside: %zu", s.active, s.stopped, s.insideStopped);
                ImGui::Text("Mean speed: %.1f km/h", s.meanKmh);
                ImGui::Text("Spawned: %llu | Arrived: %llu | Cancelled: %llu", static_cast<unsigned long long>(s.spawned), static_cast<unsigned long long>(s.arrived), static_cast<unsigned long long>(s.cancelled));
                ImGui::Text("Conflict: %zu | Exit blocked: %zu", s.conflicts, s.blocked);
                ImGui::Text("STOP: %zu | Signal: %zu | Precedence: %zu", s.stopHeld, s.signalHeld, s.precedence);
                ImGui::Text("Stopped vehicle-seconds: %.1f", s.delayVehicleSeconds);
                if (!statistics.history().empty())
                {
                    const auto& h     = statistics.history();
                    const auto offset = h.size() > 300 ? h.size() - 300 : 0;
                    std::vector<float> speeds;
                    speeds.reserve(h.size() - offset);
                    for (std::size_t i = offset; i < h.size(); ++i)
                        speeds.push_back(h[i].meanKmh);
                    ImGui::PlotLines("Mean km/h", speeds.data(), static_cast<int>(speeds.size()), 0, nullptr, 0, 130, ImVec2(0, 70));
                }
                ImGui::InputText("Audit CSV", m_csv, sizeof(m_csv));
                if (ImGui::Button("Export audit CSV"))
                    status = statistics.exportCsv(m_csv) ? "Audit CSV exported" : "Audit CSV write failed";
            }
            ImGui::End();
            if (ImGui::Begin("Vehicle Inspector"))
            {
                const Vehicle* selected = nullptr;
                for (const auto& v: vehicles.vehicles())
                    if (m_selected && v.id == *m_selected)
                    {
                        selected = &v;
                        break;
                    }
                if (!selected)
                    ImGui::TextWrapped("Activate Inspect vehicle and click a car. Selection follows its vehicle ID.");
                else
                {
                    const auto& v = *selected;
                    ImGui::Text("Vehicle %llu", static_cast<unsigned long long>(v.id));
                    ImGui::Text("Type: %d | Driver: %d", static_cast<int>(v.type), static_cast<int>(v.style));
                    ImGui::Text("Speed %.2f / %.2f km/h", v.speed * 3.6f, v.desiredSpeed * 3.6f);
                    ImGui::Text("Acceleration %.2f m/s^2", v.acceleration);
                    ImGui::Text("Route lane %zu / %zu | Distance %.2f m", v.laneIndex + 1, v.trip.route.lanes.size(), v.distance);
                    ImGui::Text("Receiver %llu", static_cast<unsigned long long>(v.receiver));
                    ImGui::Text("Path: %s | Lane change: %s", v.part == VehiclePathPart::Connection ? "Connection" : "Lane", v.laneChange ? "Active" : "None");
                    if (const auto* d = vehicles.diagnostics(v.id))
                    {
                        ImGui::TextWrapped("Junction decision: %s", decisionLabel(d->junction));
                        ImGui::Text("Target speed %.2f km/h", d->targetSpeed * 3.6f);
                        if (std::isfinite(d->leaderGap))
                            ImGui::Text("IDM gap %.2f m", d->leaderGap);
                        else
                            ImGui::TextUnformatted("IDM gap: unrestricted");
                        if (std::isfinite(d->travelLimit))
                            ImGui::Text("Hard travel limit %.3f m/tick", d->travelLimit);
                        ImGui::Text("Hard limited: %s | Paced: %s", d->hardLimited ? "yes" : "no", d->paced ? "yes" : "no");
                        ImGui::Text("Continuously stopped: %.2f s", d->stoppedSeconds);
                    }
                    if (v.part == VehiclePathPart::Lane && v.laneIndex < v.trip.route.connections.size())
                    {
                        const auto* link = network.getConnection(v.trip.route.connections[v.laneIndex]);
                        const auto* lane = network.getLane(v.trip.route.lanes[v.laneIndex]);
                        if (link && lane)
                        {
                            ImGui::Text("Next junction %u | Entry %.2f m", link->nodeId, lane->length - v.distance);
                            ImGui::Text("Sign %d | Priority %d", static_cast<int>(vehicles.approachSign(link->nodeId, lane->id)), static_cast<int>(vehicles.approachPriority(link->nodeId, lane->id)));
                            if (vehicles.signalEnabled(link->nodeId))
                            {
                                const auto signal = vehicles.signalState(link->nodeId, *lane);
                                ImGui::Text("Signal %s | Changes in %.2fs", signal.aspect == JunctionSignal::Green ? "GREEN" : signal.aspect == JunctionSignal::Yellow ? "YELLOW" : "RED", signal.remaining);
                            }
                        }
                    }
                    if (ImGui::Button("Deselect"))
                        m_selected.reset();
                }
            }
            ImGui::End();
        }

    private:
        int m_tool = 0;
        std::optional<VehicleId> m_selected;
        std::optional<LaneId> m_hoverLane;
        char m_file[256] = "traffic_sandbox.scenario";
        char m_csv[256]  = "traffic_audit.csv";
    };
}
