#pragma once

#include "city_settings_editor.h"
#include "city_editor.h"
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
        void clearSelection() { m_hover.reset(); m_cityEditor.clearSelection(); }
        void update(const aiko::InputContext& input, const aiko::Camera& camera, aiko::ivec2 viewport, RoadEditorMode mode, const LaneNetwork& network, TrafficDemandSystem& demand)
        {
            m_hover.reset();
            if (mode != RoadEditorMode::PlaceSpawner && mode != RoadEditorMode::PlaceReceiver && mode != RoadEditorMode::PlaceBuilding) return;
            if (viewport.x <= 0 || viewport.y <= 0 || ImGui::GetIO().WantCaptureMouse || input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE) || input.getMouseScrollDelta().y != 0.0f)
                return;
            const auto mouse = input.getMouseFramebufferPosition();
            if (mouse.x < 0 || mouse.y < 0 || mouse.x >= viewport.x || mouse.y >= viewport.y)
                return;
            if(mode==RoadEditorMode::PlaceBuilding && !m_cityEditor.relocating() && input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
            {
                for(const auto& [id,b]:demand.city().buildings())
                {
                    const auto p=buildingFootprint(b,network);if(!p)continue;
                    const auto center=RoadEditor::worldToScreen(p->center,viewport,camera);
                    const auto x=RoadEditor::worldToScreen(p->center+p->tangent*(b.width*.5f),viewport,camera)-center;
                    const auto y=RoadEditor::worldToScreen(p->center+p->outward*(b.depth*.5f),viewport,camera)-center;
                    const auto d=mouse-center;const float xx=x.x*x.x+x.y*x.y,yy=y.x*y.x+y.y*y.y;
                    if(xx>0&&yy>0&&std::abs(d.x*x.x+d.y*x.y)<=xx&&std::abs(d.x*y.x+d.y*y.y)<=yy)
                    {m_cityEditor.select(id);return;}
                }
            }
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
                if(mode==RoadEditorMode::PlaceBuilding)m_cityEditor.place(*m_hover,network,demand);
                else if (mode == RoadEditorMode::PlaceSpawner) demand.addSpawner(m_hover->lane, m_hover->fraction); else demand.addReceiver(m_hover->lane, m_hover->fraction);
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
            if (m_showDemandMarkers || mode == RoadEditorMode::PlaceSpawner || mode == RoadEditorMode::PlaceReceiver)
            {
                for (const auto& s: demand.spawners())
                    marker(s.endpoint, true, false);
                for (const auto& r: demand.receivers())
                {
                    marker(r.endpoint, false, false);
                    if (!r.facility.configured())
                        continue;
                    const auto* lane = network.getLane(r.endpoint.lane);
                    if (!lane)
                        continue;
                    const auto p = LaneSampler::sample(lane->samples, r.endpoint.fraction * lane->length);
                    if (!p)
                        continue;
                    const auto t = p->tangent;
                    const aiko::vec2 n{-t.y, t.x};
                    const auto center = p->position - n * (lane->width * .5f + 6.0f);
                    const auto a = center - t * 4.0f - n * 3.0f, b = center + t * 4.0f - n * 3.0f;
                    const auto c = center + t * 4.0f + n * 3.0f, d = center - t * 4.0f + n * 3.0f;
                    const aiko::Color color = r.facility.kind == FacilityKind::Residential ? aiko::Color{.3f, .8f, .45f, 1} : r.facility.kind == FacilityKind::Commercial ? aiko::Color{.3f, .65f, .95f, 1} : r.facility.kind == FacilityKind::Industrial ? aiko::Color{.95f, .6f, .2f, 1} : aiko::Color{.8f, .5f, .95f, 1};
                    constexpr float z       = .62f;
                    ctx.drawLine({a.x, a.y, z}, {b.x, b.y, z}, color);
                    ctx.drawLine({b.x, b.y, z}, {c.x, c.y, z}, color);
                    ctx.drawLine({c.x, c.y, z}, {d.x, d.y, z}, color);
                    ctx.drawLine({d.x, d.y, z}, {a.x, a.y, z}, color);
                    const float fill = std::min(1.0f, float(r.facility.parked.size()) / r.facility.capacity);
                    const auto tip   = a + (b - a) * fill;
                    ctx.drawLine({a.x, a.y, z + .01f}, {tip.x, tip.y, z + .01f}, white);
                }
            }
            if(mode==RoadEditorMode::PlaceBuilding&&m_hover)marker(m_cityEditor.outsideAccess(*m_hover,network),true,true);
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
                    const auto sign     = vehicles.approachSign(lane.endNodeId, lane.id);
                    const bool light    = vehicles.signalEnabled(lane.endNodeId);
                    const bool priority = vehicles.approachPriority(lane.endNodeId, lane.id) == ApproachPriority::Priority;
                    if (!light && sign == JunctionSign::None && !priority)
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
                        // A mixed approach has no single signal aspect. Cyan identifies movement-based control;
                        // exact red/yellow/green paths appear when the junction is selected.
                        color = vehicles.movementSignalProgram(lane.endNodeId) ? aiko::Color{.25f, .8f, 1.0f, 1.0f} : state.aspect == JunctionSignal::Green ? green : state.aspect == JunctionSignal::Yellow ? yellow : red;
                    }
                    // A priority approach has no mandatory stop line. Draw a diamond instead.
                    if (light || sign != JunctionSign::None)
                        ctx.drawLine({a.x, a.y, z}, {b.x, b.y, z}, color);
                    const auto marker = p - n * (half + 0.6f) - t * 0.7f;
                    if (!light && sign == JunctionSign::None && priority)
                    {
                        constexpr aiko::Color gold{1.0f, .85f, .20f, 1.0f};
                        const auto top = marker + t * .55f, right = marker + n * .55f;
                        const auto bottom = marker - t * .55f, left = marker - n * .55f;
                        ctx.drawLine({top.x, top.y, z}, {right.x, right.y, z}, gold);
                        ctx.drawLine({right.x, right.y, z}, {bottom.x, bottom.y, z}, gold);
                        ctx.drawLine({bottom.x, bottom.y, z}, {left.x, left.y, z}, gold);
                        ctx.drawLine({left.x, left.y, z}, {top.x, top.y, z}, gold);
                    }
                    else if (light || sign == JunctionSign::Stop)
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

        template<class Context> void renderCity(Context& ctx,const LaneNetwork& network,const TrafficDemandSystem& demand) const {m_cityEditor.render(ctx,network,demand);}
        void renderCityPanel(TrafficDemandSystem& demand,const LaneNetwork& network){m_cityEditor.panel(demand,network);}
        void renderDemandPanel(TrafficDemandSystem& demand, VehicleSystem& vehicles, const LaneNetwork& network)
        {
            ImGui::TextWrapped("Use the Source and Destination tools to place traffic endpoints on a lane.");
            ImGui::Text("Sources: %zu | Destinations: %zu", demand.spawners().size(), demand.receivers().size());
            if (ImGui::Button("Remove all endpoints"))
                ImGui::OpenPopup("Remove all endpoints?");
            if (ImGui::BeginPopupModal("Remove all endpoints?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextWrapped("Remove manual spawners, receivers and their destination-bound vehicles? Independent city buildings remain.");
                if (ImGui::Button("Remove"))
                {
                    for(const auto& r:demand.receivers())vehicles.cancelForReceiver(r.endpoint.id);
                    demand.spawners().clear(); demand.receivers().clear();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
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
                        if (ImGui::Checkbox("Freight schedule", &s.freightOnly) && s.freightOnly)
                        {
                            s.vehicleType = VehicleType::LightTruck;
                            s.destination = 0;
                        }
                        if (s.freightOnly)
                            ImGui::TextWrapped("Commercial / industrial receivers only. Spawn interval controls deliveries.");
                        int type = static_cast<int>(s.vehicleType);
                        if (ImGui::Combo("Vehicle type", &type, "Car\0Van\0Light truck\0"))
                            s.vehicleType = static_cast<VehicleType>(type);
                        if (s.freightOnly && s.vehicleType == VehicleType::Car)
                            s.vehicleType = VehicleType::LightTruck;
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
                        CitySettingsEditor::facility(r, vehicles);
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
        }
        void renderOverlayPanel()
        {
            ImGui::Checkbox("Source / destination markers", &m_showDemandMarkers);
            ImGui::Checkbox("Signs, priorities and signals", &m_showTrafficControls);
            ImGui::TextDisabled("Green source / red destination / gray disabled");
        }
        void renderDrivingPanel(VehicleSystem& vehicles)
        {
            ImGui::TextWrapped("These settings apply live. They do not restart the simulation.");
            bool row = vehicles.rightOfWayEnabled();
            if (ImGui::Checkbox("Right-of-way", &row))
                vehicles.setRightOfWayEnabled(row);
            bool predictive = vehicles.predictiveApproachEnabled();
            if (ImGui::Checkbox("Predictive approaches", &predictive))
                vehicles.setPredictiveApproachEnabled(predictive);
            bool gap = vehicles.gapAcceptanceEnabled();
            if (ImGui::Checkbox("Gap acceptance", &gap))
                vehicles.setGapAcceptanceEnabled(gap);
            bool mobil = vehicles.mobilEnabled();
            if (ImGui::Checkbox("MOBIL lane changes", &mobil))
                vehicles.setMobilEnabled(mobil);
            if (ImGui::Button("Request test lane change"))
                vehicles.requestTestLaneChange();
            ImGui::TextWrapped("Last test: %s", vehicles.lastTestAccepted() ? "Accepted" : "No eligible candidate / not run");
            ImGui::SeparatorText("Reservations and flow");
            ImGui::Text("Conflicts: %zu / %zu", vehicles.junctionConflictPairs(), vehicles.junctionMovementPairs());
            ImGui::Text("Grants: %zu | Peak/node: %zu", vehicles.junctionGrantCount(), vehicles.maxConcurrentJunctionGrants());
            ImGui::Text("Free continuations: %zu", vehicles.freeContinuationCount());
            ImGui::Text("Paced: %zu | Gaps: %zu", vehicles.junctionPacedCount(), vehicles.junctionGapOpportunityCount());
            ImGui::Text("Conflict queue: %zu", vehicles.junctionWaitingCount());
            ImGui::Text("Precedence: %zu | Blocked: %zu", vehicles.junctionPrecedenceWaitingCount(), vehicles.junctionBlockedExitCount());
            ImGui::Text("STOP: %zu | Signals: %zu", vehicles.junctionStopWaitingCount(), vehicles.junctionSignalWaitingCount());
            ImGui::Text("Lane changes: %llu / %llu", static_cast<unsigned long long>(vehicles.laneChangesCompleted()), static_cast<unsigned long long>(vehicles.laneChangesStarted()));
            if (ImGui::Button("Remove active vehicles"))
                ImGui::OpenPopup("Remove vehicles?");
            if (ImGui::BeginPopupModal("Remove vehicles?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextWrapped("Remove all active vehicles? Demand and road controls are retained.");
                if (ImGui::Button("Remove"))
                {
                    vehicles.clear();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
            ImGui::SeparatorText("Global traffic controls");
            if (ImGui::Button("Reset all traffic controls"))
                ImGui::OpenPopup("Reset traffic controls?");
            if (ImGui::BeginPopupModal("Reset traffic controls?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::TextWrapped("Remove every sign, signal and configured priority? This cannot be undone.");
                if (ImGui::Button("Reset"))
                {
                    vehicles.resetTrafficControls();
                    vehicles.resetApproachPriorities();
                    ImGui::CloseCurrentPopup();
                }
                ImGui::SameLine();
                if (ImGui::Button("Cancel"))
                    ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }
        }

    private:
        CityEditor m_cityEditor;
        bool m_showTrafficControls = true;
        bool m_showDemandMarkers   = true;
        std::optional<TrafficEndpoint> m_hover;
    };
}
