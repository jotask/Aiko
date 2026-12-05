#pragma once
#include "city/pedestrian_crossing_geometry.h"
#include "city_settings_editor.h"
#include "diagnostics/traffic_statistics.h"
#include "movement_signal_editor.h"
#include "road_editor.h"
#include "scenario/scenario_persistence.h"

#include <layers/contexts/input_context.h>
#include <models/camera.h>
#include <types/color.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <imgui.h>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <vector>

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
    enum class SandboxTool
    {
        InspectVehicle  = 0,
        Stop            = 1,
        Yield           = 2,
        Priority        = 3,
        Signals         = 4,
        ClearApproach   = 5,
        ClearSignals    = 6,
        PhaseA          = 7,
        PhaseB          = 8,
        InspectJunction = 9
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
            m_signalEditor.clear();
            m_selected.reset();
            m_hoverLane.reset();
            m_selectedJunction = InvalidNodeId;
            m_selectedApproach.reset();
            m_tool = 0;
        }
        void update(const aiko::InputContext& input, const aiko::Camera& camera, aiko::ivec2 viewport, RoadEditorMode mode, const RoadNetwork& roads, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            m_hoverLane.reset();
            if (m_selected && std::none_of(vehicles.vehicles().begin(), vehicles.vehicles().end(), [&](const auto& v) { return v.id == *m_selected; }))
                m_selected.reset();
            if (m_selectedJunction != InvalidNodeId && !roads.getNode(m_selectedJunction))
            {
                m_selectedJunction = InvalidNodeId;
                m_selectedApproach.reset();
            }
            if (m_selectedApproach && !network.getLane(*m_selectedApproach))
                m_selectedApproach.reset();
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
            if (!clicked)
                return;
            if (tool() == SandboxTool::InspectJunction && !m_hoverLane)
            {
                // Pick the actual road node rather than assuming it is the
                // midpoint of a sampled lane connection.
                NodeId nearest = InvalidNodeId;
                float nearest2 = 24.0f * 24.0f;
                for (const auto& node: roads.nodes())
                {
                    if (std::none_of(network.connections().begin(), network.connections().end(), [&](const auto& c) { return c.nodeId == node.id; }))
                        continue;
                    const auto delta      = RoadEditor::worldToScreen(node.position, viewport, camera) - mouse;
                    const float distance2 = delta.x * delta.x + delta.y * delta.y;
                    if (distance2 < nearest2)
                    {
                        nearest2 = distance2;
                        nearest  = node.id;
                    }
                }
                selectJunction(nearest);
                return;
            }
            if (!m_hoverLane)
                return;
            const auto* lane = network.getLane(*m_hoverLane);
            if (!lane)
                return;
            const auto node = lane->endNodeId;
            selectJunction(node);
            m_selectedApproach = lane->id;
            if (tool() == SandboxTool::InspectJunction)
                return;
            switch (m_tool)
            {
                case 1:
                    vehicles.setApproachPriority(node, lane->id, ApproachPriority::Normal);
                    vehicles.setApproachSign(node, lane->id, JunctionSign::Stop);
                    break;
                case 2:
                    vehicles.setApproachPriority(node, lane->id, ApproachPriority::Normal);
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
        void render(Context& ctx, const RoadNetwork& roads, const RoadLayout& layout, const LaneNetwork& network, const VehicleSystem& vehicles) const
        {
            // Zebra stripes on the incoming lane mouths and an aggregate WALK
            // marker. This first crossing model reserves the whole junction.
            for (const auto& [node, crossing]: vehicles.pedestrianCrossings())
            {
                const auto paths = pedestrianCrossingPaths(node, layout, network);
                if (paths.empty())
                    continue;
                constexpr aiko::Color stripes{.88f, .88f, .88f, 1};
                constexpr aiko::Color walking{.25f, 1, .5f, 1};
                constexpr aiko::Color waiting{1, .72f, .2f, 1};
                for (const auto& path: paths)
                {
                    // Zebra bars run along the road, distributed across its
                    // full width (both directions and shoulders).
                    const float pitch = std::max(.55f, 2.0f * path.halfWidth / 128.0f);
                    for (float x = -path.halfWidth + pitch * .5f; x < path.halfWidth; x += pitch)
                        for (int k = -1; k <= 1; ++k)
                        {
                            const float lateral = std::clamp(x + float(k) * .07f, -path.halfWidth, path.halfWidth);
                            const auto a = path.point(lateral, .06f), b = path.point(lateral, PedestrianCrossingPath::Depth - .06f);
                            ctx.drawLine({a.x, a.y, .66f}, {b.x, b.y, .66f}, stripes);
                        }
                }
                const auto drawPedestrian = [&](unsigned i, float progress, bool isWalking)
                {
                    const auto& path   = paths[i % paths.size()];
                    const auto slot    = i / paths.size();
                    const bool reverse = slot % 2 != 0;
                    const float offset = (float(slot % 3) - 1.0f) * .28f;
                    const auto p       = path.pedestrian(progress, reverse, offset);
                    // Queued pedestrians stand behind the curb, not on asphalt.
                    const auto pos = isWalking ? p : p + path.across * ((reverse ? 1.0f : -1.0f) * (.45f + .35f * float(slot / 2)));
                    ctx.drawCircle({pos.x, pos.y, .90f}, {.22f}, 12, isWalking ? walking : waiting);
                };
                for (unsigned i = 0; i < std::min(10u, crossing.waiting); ++i)
                    drawPedestrian(i, 0.0f, false);
                for (unsigned i = 0; i < crossing.walking; ++i)
                    drawPedestrian(i, crossing.progress(), true);
            }

            constexpr aiko::Color highlight{0.25f, 0.9f, 1.0f, 1.0f};
            if (const auto* node = roads.getNode(m_selectedJunction))
            {
                const auto p = node->position;
                ctx.drawCircle({p.x, p.y, 0.81f}, {2.5f}, 32, highlight);
            }
            if (m_selectedApproach)
                if (const auto* lane = network.getLane(*m_selectedApproach); lane && !lane->samples.empty())
                {
                    const auto p = lane->samples.back().position;
                    ctx.drawCircle({p.x, p.y, 0.82f}, {1.6f}, 24, highlight);
                }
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
            if (vehicles.movementSignalProgram(m_selectedJunction))
            {
                for (const auto& link: network.connections())
                    if (link.nodeId == m_selectedJunction)
                    {
                        const auto* lane = network.getLane(link.id.from);
                        if (!lane)
                            continue;
                        const auto state        = vehicles.signalState(link.nodeId, *lane, link.id);
                        const aiko::Color color = state.aspect == JunctionSignal::Green ? aiko::Color{.2f, .95f, .35f, 1} : state.aspect == JunctionSignal::Yellow ? aiko::Color{1, .8f, .15f, 1} : aiko::Color{1, .25f, .25f, 1};
                        for (std::size_t i = 1; i < link.samples.size(); ++i)
                        {
                            const auto a = link.samples[i - 1].position, b = link.samples[i].position;
                            ctx.drawLine({a.x, a.y, .83f}, {b.x, b.y, .83f}, color);
                        }
                    }
            }
        }
        void renderScenarioPanel()
        {
            ImGui::TextWrapped("Presets and saved definitions replace the network. Playback speed and pause state are retained.");
            ImGui::Combo("Preset", &selectedPreset, ScenarioNames, static_cast<int>(std::size(ScenarioNames)));
            if (ImGui::Button("Load preset"))
                requestAction(SandboxAction::Preset);
            ImGui::SameLine();
            if (ImGui::Button("Reset"))
                requestAction(SandboxAction::Reset);
            ImGui::SeparatorText("Scenario file");
            ImGui::InputText("Path", m_file, sizeof(m_file));
            if (ImGui::Button("Save"))
                requestAction(SandboxAction::Save);
            ImGui::SameLine();
            if (ImGui::Button("Open"))
                requestAction(SandboxAction::Load);
            ImGui::TextWrapped("%s", status.c_str());
        }
        // Destructive commands from any workspace panel are confirmed once.
        void requestAction(SandboxAction action)
        {
            if (action == SandboxAction::Save)
            {
                pending = action;
                return;
            }
            m_confirmAction    = action;
            m_openConfirmation = true;
        }
        void renderConfirmation()
        {
            if (m_openConfirmation)
            {
                ImGui::OpenPopup("Replace simulation?##workspace");
                m_openConfirmation = false;
            }
            if (ImGui::BeginPopupModal("Replace simulation?##workspace", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextWrapped("%s", m_confirmAction == SandboxAction::RestartTraffic ? "Restart vehicles, demand counters and simulation time. Roads and controls are retained." : "Replace the current scenario. Unsaved network edits will be lost.");
                ImGui::TextUnformatted("Playback speed and running state are retained.");
                if (ImGui::Button("Continue"))
                {
                    pending = m_confirmAction;
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }
        void renderAuditPanel(const TrafficStatistics& statistics, const TrafficDemandSystem& demand)
        {
            ImGui::SeparatorText("Journey lifecycle");
            const auto& j = demand.journeys().counts();
            ImGui::Text("Requested: %llu | Queued: %llu", static_cast<unsigned long long>(j.requested), static_cast<unsigned long long>(j.pending));
            ImGui::Text("Active: %llu | Arrived: %llu", static_cast<unsigned long long>(j.active), static_cast<unsigned long long>(j.arrived));
            ImGui::Text("Cancelled: %llu | Rejected: %llu", static_cast<unsigned long long>(j.cancelled), static_cast<unsigned long long>(j.rejected));
            ImGui::Text("Completed trips: mean queue %.2fs / travel %.2fs", j.meanQueue(), j.meanTravel());
            ImGui::InputText("Journey CSV", m_journeyCsv, sizeof(m_journeyCsv));
            if (ImGui::Button("Export journey CSV"))
                status = demand.journeys().exportCsv(m_journeyCsv) ? "Journey CSV exported" : "Journey CSV write failed";
            ImGui::SeparatorText("Audit (one-second samples)");
            const auto& city=demand.city();
            ImGui::Text("City: %zu buildings | %zu freight jobs",city.buildings().size(),city.cargoJobs().size());
            ImGui::Text("Deliveries %llu | Delivered %.1f | Lost %.1f",static_cast<unsigned long long>(city.metrics().deliveries),city.metrics().deliveredUnits,city.metrics().lostUnits);
            ImGui::Text("Commutes %llu | Returns %llu",static_cast<unsigned long long>(city.metrics().commutes),static_cast<unsigned long long>(city.metrics().returns));
            const auto& s = statistics.latest();
            ImGui::Text("Active: %zu | Stopped: %zu | Inside: %zu", s.active, s.stopped, s.insideStopped);
            ImGui::Text("Mean speed: %.1f km/h", s.meanKmh);
            ImGui::Text("Ring lane vehicle-seconds: outside %.1f / inner %.1f", s.ringOuterVehicleSeconds, s.ringInnerVehicleSeconds);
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
        void renderVehiclePanel(const VehicleSystem& vehicles, const LaneNetwork& network,const TrafficDemandSystem& demand)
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
                ImGui::Text("Policy percentile: %u", v.policyRoll);
                ImGui::Text("Type: %d | Driver: %d", static_cast<int>(v.type), static_cast<int>(v.style));
                ImGui::Text("Speed %.2f / %.2f km/h", v.speed * 3.6f, v.desiredSpeed * 3.6f);
                ImGui::Text("Acceleration %.2f m/s^2", v.acceleration);
                ImGui::Text("Route lane %zu / %zu | Distance %.2f m", v.laneIndex + 1, v.trip.route.lanes.size(), v.distance);
                ImGui::Text("Receiver %llu", static_cast<unsigned long long>(v.receiver));
                if(const auto* journey=demand.journeys().activeVehicle(v.id))
                {
                    const auto& q=journey->request;
                    ImGui::Text("Journey: %s #%llu",journeyOriginName(q.origin),static_cast<unsigned long long>(journey->id));
                    if(buildingJourney(q.origin))
                    {
                        const auto* a=demand.city().find(q.source);const auto* b=demand.city().find(q.destination);
                        ImGui::TextWrapped("%s -> %s",a?a->name.c_str():"Missing",b?b->name.c_str():"Missing");
                        if(q.origin==JourneyOrigin::Cargo)ImGui::Text("Cargo: %.1f %s",q.cargoUnits,demand.city().resourceName(q.resourceId));
                    }
                }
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
                            const auto signal = vehicles.signalState(link->nodeId, *lane, link->id);
                            ImGui::Text("Signal %s | Changes in %.2fs", signal.aspect == JunctionSignal::Green ? "GREEN" : signal.aspect == JunctionSignal::Yellow ? "YELLOW" : "RED", signal.remaining);
                        }
                    }
                }
                if (ImGui::Button("Deselect"))
                    m_selected.reset();
            }
        }
        void setTool(SandboxTool tool)
        {
            m_tool = static_cast<int>(tool);
            if (tool == SandboxTool::InspectVehicle)
            {
                m_selectedJunction = InvalidNodeId;
                m_selectedApproach.reset();
            }
            else
                m_selected.reset();
        }
        SandboxTool tool() const
        {
            return static_cast<SandboxTool>(m_tool);
        }
        NodeId selectedJunction() const
        {
            return m_selectedJunction;
        }
        void selectJunction(NodeId node)
        {
            if (m_selectedJunction != node)
                m_selectedApproach.reset();
            m_selectedJunction = node;
            m_selected.reset();
        }
        void renderJunctionPanel(const LaneNetwork& network, VehicleSystem& vehicles)
        {
            // Group approaches by road and direction: signs, priorities and
            // phases are approach controls, not individual lane properties.
            std::map<NodeId, std::map<std::pair<SegmentId, LaneDirection>, LaneId>> nodes;
            for (const auto& link: network.connections())
                nodes[link.nodeId].try_emplace(std::pair{link.id.from.segmentId, link.id.from.direction}, link.id.from);
            if (!nodes.contains(m_selectedJunction))
            {
                m_selectedJunction = InvalidNodeId;
                m_selectedApproach.reset();
            }
            const std::string label = m_selectedJunction == InvalidNodeId ? "Select in scene" : "Junction " + std::to_string(m_selectedJunction);
            if (ImGui::BeginCombo("Junction", label.c_str()))
            {
                for (const auto& [node, approaches]: nodes)
                {
                    const auto name = "Junction " + std::to_string(node);
                    if (ImGui::Selectable(name.c_str(), node == m_selectedJunction))
                        selectJunction(node);
                }
                ImGui::EndCombo();
            }
            if (m_selectedJunction == InvalidNodeId)
            {
                ImGui::TextWrapped("Choose the Junction tool, then click a junction centre or incoming lane mouth. You can also use the list above.");
                return;
            }
            const auto node        = m_selectedJunction;
            const auto& approaches = nodes.at(node);
            ImGui::PushID(static_cast<int>(node));
            ImGui::Text("%zu incoming approaches", approaches.size());
            CitySettingsEditor::junction(node, network, vehicles, status);
            if (!status.empty())
                ImGui::TextWrapped("%s", status.c_str());
            bool signals = vehicles.signalEnabled(node);
            if (ImGui::Checkbox("Signalized junction", &signals))
                vehicles.setSignalEnabled(node, signals);
            if (signals)
            {
                if (!vehicles.movementSignalProgram(node))
                {
                    auto plan    = vehicles.signalPlan(node);
                    bool changed = ImGui::SliderFloat("Green A", &plan.greenA, 5, 90, "%.1f s");
                    changed |= ImGui::SliderFloat("Green B", &plan.greenB, 5, 90, "%.1f s");
                    changed |= ImGui::SliderFloat("Yellow", &plan.yellow, 2, 10, "%.1f s");
                    changed |= ImGui::SliderFloat("All red", &plan.allRed, 1, 10, "%.1f s");
                    if (changed)
                        vehicles.setSignalPlan(node, plan);
                }
                m_signalEditor.renderPanel(node, network, vehicles);
                ImGui::TextDisabled("Signals override static signs while enabled.");
            }
            else
            {
                if (ImGui::Button("All-way STOP"))
                    for (const auto& [key, id]: approaches)
                    {
                        (void) key;
                        vehicles.setApproachPriority(node, id, ApproachPriority::Normal);
                        vehicles.setApproachSign(node, id, JunctionSign::Stop);
                    }
                ImGui::SameLine();
                if (ImGui::Button("Uncontrolled"))
                    for (const auto& [key, id]: approaches)
                    {
                        (void) key;
                        vehicles.setApproachSign(node, id, JunctionSign::None);
                        vehicles.setApproachPriority(node, id, ApproachPriority::Normal);
                    }
            }
            ImGui::SeparatorText("Incoming approaches");
            for (const auto& [key, id]: approaches)
            {
                const auto* lane = network.getLane(id);
                if (!lane)
                    continue;
                const std::string title = "Road " + std::to_string(key.first) + (key.second == LaneDirection::Forward ? " / forward" : " / backward");
                const bool selected     = m_selectedApproach && m_selectedApproach->segmentId == id.segmentId && m_selectedApproach->direction == id.direction;
                ImGui::PushID(title.c_str());
                if (ImGui::Selectable(title.c_str(), selected))
                    m_selectedApproach = id;
                if (selected)
                    ImGui::TextDisabled("Selected in world");
                if (signals)
                {
                    if (vehicles.movementSignalProgram(node))
                    {
                        ImGui::TextDisabled("Movement phases configured above");
                        ImGui::PopID();
                        continue;
                    }
                    int group = vehicles.signalGroup(node, *lane);
                    if (ImGui::Combo("Phase", &group, "A\0B\0"))
                        vehicles.setSignalGroup(node, id, group);
                    const auto state = vehicles.signalState(node, *lane);
                    const bool green = state.aspect == JunctionSignal::Green, yellow = state.aspect == JunctionSignal::Yellow;
                    ImGui::TextColored(green ? ImVec4(.25f, .9f, .4f, 1) : yellow ? ImVec4(1, .78f, .2f, 1) : ImVec4(1, .35f, .35f, 1), "%s | %.1f s", green ? "GREEN" : yellow ? "YELLOW" : "RED", state.remaining);
                }
                else
                {
                    int sign     = static_cast<int>(vehicles.approachSign(node, id));
                    int priority = static_cast<int>(vehicles.approachPriority(node, id));
                    // Present the effective policy in a single control. A sign
                    // takes precedence over a previously assigned priority.
                    int control = sign == static_cast<int>(JunctionSign::Stop) ? 3 : sign == static_cast<int>(JunctionSign::Yield) ? 2 : priority == static_cast<int>(ApproachPriority::Priority) ? 1 : priority == static_cast<int>(ApproachPriority::Yield) ? 2 : 0;
                    if (ImGui::Combo("Control", &control, "Normal / uncontrolled\0Priority road\0Yield / give way\0STOP\0"))
                    {
                        vehicles.setApproachPriority(node, id, control == 1 ? ApproachPriority::Priority : ApproachPriority::Normal);
                        vehicles.setApproachSign(node, id, control == 2 ? JunctionSign::Yield : control == 3 ? JunctionSign::Stop : JunctionSign::None);
                    }
                }
                ImGui::Separator();
                ImGui::PopID();
            }
            ImGui::PopID();
            ImGui::TextWrapped("Changes are live. Vehicles already committed to a movement retain their existing safety protection.");
        }

    private:
        MovementSignalEditor m_signalEditor;
        int m_tool                = 0;
        NodeId m_selectedJunction = InvalidNodeId;
        std::optional<LaneId> m_selectedApproach;
        SandboxAction m_confirmAction = SandboxAction::None;
        bool m_openConfirmation       = false;
        std::optional<VehicleId> m_selected;
        std::optional<LaneId> m_hoverLane;
        char m_file[256]       = "traffic_sandbox.scenario";
        char m_csv[256]        = "traffic_audit.csv";
        char m_journeyCsv[256] = "traffic_journeys.csv";
    };
}
