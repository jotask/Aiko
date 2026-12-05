#pragma once

#include "demand/traffic_demand_system.h"
#include "road_editor.h"
#include "simulation/simulation_clock.h"

#include <layers/contexts/input_context.h>
#include <models/camera.h>
#include <types/color.h>

#include <imgui.h>
#include <map>
#include <string>
#include <utility>

namespace ts
{
    class TrafficEndpointEditor
    {
    public:
        void update(const aiko::InputContext& input, const aiko::Camera& camera, aiko::ivec2 viewport, RoadEditorMode mode, const LaneNetwork& network, TrafficDemandSystem& demand)
        {
            m_hover.reset();
            if (mode != RoadEditorMode::PlaceSpawner && mode != RoadEditorMode::PlaceReceiver)
                return;
            if (viewport.x <= 0 || viewport.y <= 0 || ImGui::GetIO().WantCaptureMouse || input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE) || input.getMouseScrollDelta().y != 0.0f)
                return;
            const auto mouse = input.getMouseFramebufferPosition();
            if (mouse.x < 0 || mouse.y < 0 || mouse.x >= viewport.x || mouse.y >= viewport.y)
                return;
            float best = 14.0f * 14.0f;
            for (const auto& lane: network.lanes())
            {
                if (lane.length <= 0.0f)
                    continue;
                for (std::size_t i = 1; i < lane.samples.size(); ++i)
                {
                    const auto& a      = lane.samples[i - 1];
                    const auto& b      = lane.samples[i];
                    const auto p       = RoadEditor::worldToScreen(a.position, viewport, camera);
                    const auto q       = RoadEditor::worldToScreen(b.position, viewport, camera);
                    const auto d       = q - p;
                    const float length = d.x * d.x + d.y * d.y;
                    if (!(length > 0.00001f))
                        continue;
                    const auto offset    = mouse - p;
                    const float t        = std::clamp((offset.x * d.x + offset.y * d.y) / length, 0.0f, 1.0f);
                    const auto error     = mouse - (p + d * t);
                    const float distance = error.x * error.x + error.y * error.y;
                    if (distance >= best)
                        continue;
                    best    = distance;
                    m_hover = TrafficEndpoint{0, lane.id, (a.distance + (b.distance - a.distance) * t) / lane.length, true};
                }
            }
            if (m_hover && input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
            {
                if (mode == RoadEditorMode::PlaceSpawner)
                    demand.addSpawner(m_hover->lane, m_hover->fraction);
                else
                    demand.addReceiver(m_hover->lane, m_hover->fraction);
            }
        }

        template<class Context>
        void render(Context& ctx, const LaneNetwork& network, const TrafficDemandSystem& demand, RoadEditorMode mode, const VehicleSystem& vehicles) const
        {
            constexpr aiko::Color green{0.20f, 0.95f, 0.35f, 1.0f};
            constexpr aiko::Color red{1.0f, 0.25f, 0.25f, 1.0f};
            constexpr aiko::Color gray{0.55f, 0.55f, 0.55f, 1.0f};
            constexpr aiko::Color white{1.0f, 1.0f, 1.0f, 1.0f};
            const auto marker = [&](const TrafficEndpoint& e, bool source, bool preview)
            {
                const auto* lane = network.getLane(e.lane);
                if (!lane)
                    return;
                const auto pose = LaneSampler::sample(lane->samples, e.fraction * lane->length);
                if (!pose)
                    return;
                const auto p = pose->position;
                const auto t = pose->tangent;
                const aiko::vec2 n{-t.y, t.x};
                const auto color  = preview ? white : !e.enabled ? gray : source ? green : red;
                constexpr float z = 0.60f;
                ctx.drawCircle({p.x, p.y, z}, {0.75f}, 24, color);
                const auto tip = p + t * 1.35f;
                ctx.drawLine({p.x, p.y, z}, {tip.x, tip.y, z}, color);
                const auto a = tip - t * 0.4f + n * 0.3f;
                const auto b = tip - t * 0.4f - n * 0.3f;
                ctx.drawLine({tip.x, tip.y, z}, {a.x, a.y, z}, color);
                ctx.drawLine({tip.x, tip.y, z}, {b.x, b.y, z}, color);
            };
            for (const auto& s: demand.spawners())
                marker(s.endpoint, true, false);
            for (const auto& r: demand.receivers())
                marker(r.endpoint, false, false);
            if (m_hover && (mode == RoadEditorMode::PlaceSpawner || mode == RoadEditorMode::PlaceReceiver))
                marker(*m_hover, mode == RoadEditorMode::PlaceSpawner, true);
            if (m_showTrafficControls)
            {
                // The caller already batches this dynamic overlay in m_endpointMesh.
                constexpr aiko::Color yellow{1.0f, 0.8f, 0.15f, 1.0f};
                constexpr aiko::Color orange{1.0f, 0.45f, 0.1f, 1.0f};
                constexpr float z = 0.64f;
                for (const auto& lane: network.lanes())
                {
                    const auto sign  = vehicles.approachSign(lane.endNodeId, lane.id);
                    const bool light = vehicles.signalEnabled(lane.endNodeId);
                    if (!light && sign == JunctionSign::None)
                        continue;
                    if (lane.samples.empty() || lane.length <= 0.0f)
                        continue;
                    const auto sample = LaneSampler::sample(lane.samples, std::max(0.0f, lane.length - 0.4f));
                    if (!sample)
                        continue;
                    const auto p = sample->position;
                    const auto t = sample->tangent;
                    const aiko::vec2 n{-t.y, t.x};
                    const float half = lane.width * 0.42f;
                    const auto a = p - n * half, b = p + n * half;
                    auto color = sign == JunctionSign::Stop ? red : orange;
                    if (light)
                    {
                        const auto state = vehicles.signalState(lane.endNodeId, lane);
                        color            = state.aspect == JunctionSignal::Green ? green : state.aspect == JunctionSignal::Yellow ? yellow : red;
                    }
                    ctx.drawLine({a.x, a.y, z}, {b.x, b.y, z}, color);
                    const auto marker = p - n * (half + 0.6f) - t * 0.7f;
                    if (light || sign == JunctionSign::Stop)
                        ctx.drawCircle({marker.x, marker.y, z}, {0.5f}, light ? 12 : 8, color);
                    else
                    {
                        const auto l   = marker - n * 0.45f - t * 0.35f;
                        const auto r   = marker + n * 0.45f - t * 0.35f;
                        const auto tip = marker + t * 0.5f;
                        ctx.drawLine({l.x, l.y, z}, {r.x, r.y, z}, color);
                        ctx.drawLine({r.x, r.y, z}, {tip.x, tip.y, z}, color);
                        ctx.drawLine({tip.x, tip.y, z}, {l.x, l.y, z}, color);
                    }
                }
            }
        }

        void renderImgui(TrafficDemandSystem& demand, VehicleSystem& vehicles, const LaneNetwork& network, bool& paused, float& timeScale, SimulationClock& clock)
        {
            ImGui::SetNextWindowSize(ImVec2(360, 440), ImGuiCond_FirstUseEver);
            if (!ImGui::Begin("Traffic Demand"))
            {
                ImGui::End();
                return;
            }
            ImGui::TextUnformatted("Use Place Spawner / Place Receiver in Road Editor.");
            ImGui::Checkbox("Pause simulation", &paused);
            ImGui::SameLine();
            ImGui::BeginDisabled(!paused);
            if (ImGui::Button("Step 1 tick"))
                clock.requestStep();
            ImGui::EndDisabled();
            ImGui::Text("Simulation: %.2f s | Tick: %llu", clock.simulatedSeconds(), static_cast<unsigned long long>(clock.ticks()));
            ImGui::Text("Ticks/frame: %u | Dropped time: %.2f s", clock.lastFrameTicks(), clock.droppedSeconds());
            ImGui::SliderFloat("Simulation speed", &timeScale, 0.25f, 4.0f, "%.2fx");
            ImGui::Text("Active vehicles: %zu / %zu", vehicles.vehicles().size(), VehicleSystem::MaxVehicles);
            std::size_t stopped = 0;
            float totalSpeed    = 0.0f;
            for (const auto& v: vehicles.vehicles())
            {
                totalSpeed += v.speed;
                if (v.speed < 0.15f)
                    ++stopped;
            }
            const float meanSpeed = vehicles.vehicles().empty() ? 0.0f : totalSpeed * 3.6f / static_cast<float>(vehicles.vehicles().size());
            ImGui::Text("Stopped: %zu | Mean speed: %.1f km/h", stopped, meanSpeed);
            ImGui::Text("Cancelled trips: %llu", static_cast<unsigned long long>(vehicles.cancelled()));
            ImGui::Text("Junction conflicts: %zu / %zu movement pairs", vehicles.junctionConflictPairs(), vehicles.junctionMovementPairs());
            ImGui::Text("Junction grants: %zu | Peak at one junction: %zu", vehicles.junctionGrantCount(), vehicles.maxConcurrentJunctionGrants());
            bool rightOfWay = vehicles.rightOfWayEnabled();
            if (ImGui::Checkbox("Enable right-of-way", &rightOfWay))
                vehicles.setRightOfWayEnabled(rightOfWay);
            ImGui::Text("Waiting behind precedence queue: %zu", vehicles.junctionPrecedenceWaitingCount());
            if (ImGui::CollapsingHeader("Junction approach priorities"))
            {
                ImGui::TextWrapped("Set priority for each incoming road at a junction. Equal priority uses right-hand and opposing-turn rules. Existing grants are retained.");
                if (ImGui::Button("Reset all approach priorities"))
                    vehicles.resetApproachPriorities();
                std::map<NodeId, std::map<std::pair<SegmentId, LaneDirection>, LaneId>> approaches;
                for (const auto& link: network.connections())
                    approaches[link.nodeId].try_emplace(std::pair{link.id.from.segmentId, link.id.from.direction}, link.id.from);
                for (const auto& [node, roads]: approaches)
                {
                    if (roads.size() < 2)
                        continue;
                    const auto nodeLabel = "Junction " + std::to_string(node);
                    if (!ImGui::TreeNode(nodeLabel.c_str()))
                        continue;
                    for (const auto& [key, lane]: roads)
                    {
                        const auto label = "Road " + std::to_string(key.first) + (key.second == LaneDirection::Forward ? " (forward)" : " (backward)");
                        int priority     = static_cast<int>(vehicles.approachPriority(node, lane));
                        if (ImGui::Combo(label.c_str(), &priority, "Yield\0Normal\0Priority\0"))
                            vehicles.setApproachPriority(node, lane, static_cast<ApproachPriority>(priority));
                    }
                    ImGui::TreePop();
                }
            }
            ImGui::Checkbox("Show traffic control markers", &m_showTrafficControls);
            bool gaps = vehicles.gapAcceptanceEnabled();
            if (ImGui::Checkbox("Predictive gap acceptance", &gaps))
                vehicles.setGapAcceptanceEnabled(gaps);
            ImGui::Text("Gap opportunities: %zu | Waiting at STOP: %zu | Signal held: %zu", vehicles.junctionGapOpportunityCount(), vehicles.junctionStopWaitingCount(), vehicles.junctionSignalWaitingCount());
            if (ImGui::CollapsingHeader("Traffic controls (signals / signs)"))
            {
                ImGui::TextWrapped("Select a junction and configure its incoming approaches. Signals override signs. Existing committed movements always clear safely.");
                if (ImGui::Button("Reset all traffic controls"))
                    vehicles.resetTrafficControls();
                std::map<NodeId, std::map<std::pair<SegmentId, LaneDirection>, LaneId>> controls;
                for (const auto& link: network.connections())
                    controls[link.nodeId].try_emplace(std::pair{link.id.from.segmentId, link.id.from.direction}, link.id.from);
                for (const auto& [node, roads]: controls)
                {
                    if (roads.size() < 2)
                        continue;
                    const auto title = "Controls - Junction " + std::to_string(node);
                    if (!ImGui::TreeNode(title.c_str()))
                        continue;
                    bool enabled = vehicles.signalEnabled(node);
                    if (ImGui::Checkbox("Traffic lights", &enabled))
                        vehicles.setSignalEnabled(node, enabled);
                    if (enabled)
                    {
                        auto p       = vehicles.signalPlan(node);
                        bool changed = ImGui::SliderFloat("Green A (s)", &p.greenA, 5.0f, 90.0f, "%.1f");
                        changed |= ImGui::SliderFloat("Green B (s)", &p.greenB, 5.0f, 90.0f, "%.1f");
                        changed |= ImGui::SliderFloat("Yellow (s)", &p.yellow, 2.0f, 10.0f, "%.1f");
                        changed |= ImGui::SliderFloat("All red (s)", &p.allRed, 1.0f, 10.0f, "%.1f");
                        if (changed)
                            vehicles.setSignalPlan(node, p);
                    }
                    for (const auto& [key, id]: roads)
                    {
                        const auto* lane = network.getLane(id);
                        if (!lane)
                            continue;
                        const auto label = "Road " + std::to_string(key.first) + (key.second == LaneDirection::Forward ? " (forward)" : " (backward)");
                        ImGui::PushID(label.c_str());
                        ImGui::TextUnformatted(label.c_str());
                        if (enabled)
                        {
                            int group = vehicles.signalGroup(node, *lane);
                            if (ImGui::Combo("Phase group", &group, "A\0B\0"))
                                vehicles.setSignalGroup(node, id, group);
                            const auto state   = vehicles.signalState(node, *lane);
                            const char* aspect = state.aspect == JunctionSignal::Green ? "GREEN" : state.aspect == JunctionSignal::Yellow ? "YELLOW" : "RED";
                            const ImVec4 color = state.aspect == JunctionSignal::Green ? ImVec4(0.25f, 0.9f, 0.35f, 1) : state.aspect == JunctionSignal::Yellow ? ImVec4(1, 0.8f, 0.15f, 1) : ImVec4(1, 0.25f, 0.25f, 1);
                            ImGui::TextColored(color, "%s | %.1f s", aspect, state.remaining);
                        }
                        else
                        {
                            int sign = static_cast<int>(vehicles.approachSign(node, id));
                            if (ImGui::Combo("Sign", &sign, "None\0Yield\0Stop\0"))
                                vehicles.setApproachSign(node, id, static_cast<JunctionSign>(sign));
                        }
                        ImGui::PopID();
                    }
                    ImGui::TreePop();
                }
            }
            ImGui::Text("Free road continuations: %zu",vehicles.freeContinuationCount());
            bool predictive = vehicles.predictiveApproachEnabled();
            if (ImGui::Checkbox("Predictive junction approaches", &predictive))
                vehicles.setPredictiveApproachEnabled(predictive);
            ImGui::Text("Paced: %zu | Waiting conflicts: %zu | Blocked exits: %zu", vehicles.junctionPacedCount(), vehicles.junctionWaitingCount(), vehicles.junctionBlockedExitCount());
            std::size_t stoppedInside = 0;
            for (const auto& v: vehicles.vehicles())
                if (v.part == VehiclePathPart::Connection && v.speed < 0.15f)
                    ++stoppedInside;
            ImGui::Text("Stopped inside junction: %zu", stoppedInside);
            bool mobil = vehicles.mobilEnabled();
            if (ImGui::Checkbox("Enable MOBIL", &mobil))
                vehicles.setMobilEnabled(mobil);
            if (ImGui::Button("Request test lane change"))
                vehicles.requestTestLaneChange();
            ImGui::Text("Last test: %s", vehicles.lastTestAccepted() ? "Accepted" : "No eligible candidate / not run");
            ImGui::Text("Lane changes: %llu started / %llu completed", static_cast<unsigned long long>(vehicles.laneChangesStarted()), static_cast<unsigned long long>(vehicles.laneChangesCompleted()));
            if (ImGui::Button("Clear vehicles"))
                vehicles.clear();
            ImGui::SameLine();
            if (ImGui::Button("Clear endpoints"))
            {
                vehicles.clear();
                demand.spawners().clear();
                demand.receivers().clear();
            }
            ImGui::Separator();
            auto& spawners = demand.spawners();
            if (ImGui::CollapsingHeader("Spawners", ImGuiTreeNodeFlags_DefaultOpen))
            {
                for (std::size_t i = 0; i < spawners.size();)
                {
                    auto& s         = spawners[i];
                    const auto name = "Spawner " + std::to_string(s.endpoint.id);
                    ImGui::PushID(name.c_str());
                    bool remove = false;
                    if (ImGui::TreeNode(name.c_str()))
                    {
                        if (!network.getLane(s.endpoint.lane))
                            ImGui::TextUnformatted("Lane unavailable");
                        ImGui::Checkbox("Enabled", &s.endpoint.enabled);
                        ImGui::SliderFloat("Position", &s.endpoint.fraction, 0.0f, 1.0f, "%.2f");
                        ImGui::SliderFloat("Interval (s)", &s.interval, 0.2f, 60.0f);
                        ImGui::SliderFloat("Desired speed (km/h)", &s.speedKmh, 5.0f, 130.0f, "%.2f");
                        int type = static_cast<int>(s.vehicleType);
                        if (ImGui::Combo("Vehicle type", &type, "Car\0Van\0Light truck\0"))
                            s.vehicleType = static_cast<VehicleType>(type);
                        int style = static_cast<int>(s.driverStyle);
                        if (ImGui::Combo("Driver style", &style, "Cautious\0Normal\0Assertive\0"))
                            s.driverStyle = static_cast<DriverStyle>(style);
                        std::string destination = s.destination ? "Receiver " + std::to_string(s.destination) : "Any reachable";
                        if (ImGui::BeginCombo("Destination", destination.c_str()))
                        {
                            if (ImGui::Selectable("Any reachable", s.destination == 0))
                                s.destination = 0;
                            for (const auto& r: demand.receivers())
                            {
                                const auto label = "Receiver " + std::to_string(r.endpoint.id);
                                if (ImGui::Selectable(label.c_str(), s.destination == r.endpoint.id))
                                    s.destination = r.endpoint.id;
                            }
                            ImGui::EndCombo();
                        }
                        ImGui::Text("Spawned: %llu", static_cast<unsigned long long>(s.spawned));
                        remove = ImGui::Button("Remove");
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                    if (remove)
                        spawners.erase(spawners.begin() + i);
                    else
                        ++i;
                }
            }
            auto& receivers = demand.receivers();
            if (ImGui::CollapsingHeader("Receivers", ImGuiTreeNodeFlags_DefaultOpen))
            {
                for (std::size_t i = 0; i < receivers.size();)
                {
                    auto& r         = receivers[i];
                    const auto name = "Receiver " + std::to_string(r.endpoint.id);
                    ImGui::PushID(name.c_str());
                    bool remove = false;
                    if (ImGui::TreeNode(name.c_str()))
                    {
                        if (!network.getLane(r.endpoint.lane))
                            ImGui::TextUnformatted("Lane unavailable");
                        bool changed = ImGui::Checkbox("Enabled", &r.endpoint.enabled);
                        changed |= ImGui::SliderFloat("Position", &r.endpoint.fraction, 0.0f, 1.0f, "%.2f");
                        if (changed)
                            vehicles.cancelForReceiver(r.endpoint.id); // only affected trips
                        ImGui::Text("Received: %llu", static_cast<unsigned long long>(r.received));
                        remove = ImGui::Button("Remove");
                        ImGui::TreePop();
                    }
                    ImGui::PopID();
                    if (remove)
                    {
                        for (auto& s: spawners)
                            if (s.destination == r.endpoint.id)
                                s.destination = 0;
                        vehicles.cancelForReceiver(r.endpoint.id);
                        receivers.erase(receivers.begin() + i);
                    }
                    else
                        ++i;
                }
            }
            ImGui::End();
        }

    private:
        bool m_showTrafficControls = true;
        std::optional<TrafficEndpoint> m_hover;
    };
}
