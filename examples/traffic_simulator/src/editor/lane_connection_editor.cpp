#include "lane_connection_editor.h"

#include "lane/lane_connection_builder.h"
#include "road/road_network.h"
#include "road_editor.h"

#include <layers/contexts/input_context.h>
#include <layers/contexts/render_context.h>
#include <models/camera.h>

#include <cmath>
#include <imgui.h>

namespace ts
{
    namespace
    {

        constexpr float LaneHighlightDepth = 0.15f;
        constexpr float HighlightDepth     = 0.16f;
        constexpr float ConnectionDepth    = 0.20f;
        constexpr float PreviewDepth       = 0.25f;
        constexpr float EndpointDepth      = 0.30f;

        constexpr uint32_t CircleResolution = 24;

        constexpr aiko::Color JunctionColor = {0.25f, 0.55f, 0.85f, 0.15f};
        constexpr aiko::Color IncomingColor = {1.0f, 0.55f, 0.15f, 1.0f};
        constexpr aiko::Color OutgoingColor = {0.60f, 0.65f, 0.70f, 1.0f};
        constexpr aiko::Color EnabledColor  = {0.25f, 0.90f, 0.45f, 1.0f};
        constexpr aiko::Color DisabledColor = {0.95f, 0.25f, 0.25f, 1.0f};
        constexpr aiko::Color ManualColor   = {0.30f, 0.80f, 1.0f, 1.0f};
        constexpr aiko::Color InactiveColor = {0.15f, 0.35f, 0.95f, 1.0f};

        constexpr aiko::Color SelectedLaneHighlight  = {1.0f, 1.0f, 0.0f, 0.28f};
        constexpr aiko::Color HoveredLaneHighlight   = {1.0f, 0.65f, 0.20f, 0.25f};
        constexpr aiko::Color ConnectedLaneHighlight = {0.25f, 0.90f, 0.45f, 0.18f};
        constexpr aiko::Color TargetLaneHighlight    = {0.75f, 0.85f, 1.0f, 0.25f};

        aiko::vec3 toPosition(aiko::vec2 position, float depth)
        {
            return {position.x, position.y, depth};
        }

        const char* directionName(LaneDirection direction)
        {
            return direction == LaneDirection::Forward ? "Forward" : "Backward";
        }
    }

    const RoadJunctionGeometry* LaneConnectionEditor::findJunction(const RoadLayout& layout, NodeId nodeId)
    {
        for (const RoadJunctionGeometry& junction: layout.junctions)
        {
            if (junction.nodeId == nodeId)
            {
                return &junction;
            }
        }

        return nullptr;
    }

    NodeId LaneConnectionEditor::findHoveredJunction(const RoadNetwork& roads, const RoadLayout& layout, aiko::vec2 mousePosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const
    {
        NodeId closestId = InvalidNodeId;

        float closestDistance = m_junctionPickRadiusPixels * m_junctionPickRadiusPixels;

        for (const RoadJunctionGeometry& junction: layout.junctions)
        {
            const RoadNode* node = roads.getNode(junction.nodeId);

            if (node == nullptr)
            {
                continue;
            }

            const auto screenPosition = RoadEditor::worldToScreen(node->position, viewportSize, camera);

            const float distance = aiko::math::distanceSquared(mousePosition, screenPosition);

            if (distance <= closestDistance)
            {
                closestDistance = distance;
                closestId       = node->id;
            }
        }

        return closestId;
    }

    std::optional<LaneId> LaneConnectionEditor::findHoveredLane(const LaneNetwork& lanes, aiko::vec2 mousePosition, const aiko::Camera& camera, aiko::ivec2 viewportSize, bool incoming) const
    {
        std::optional<LaneId> closest;

        float closestDistance = m_lanePickRadiusPixels * m_lanePickRadiusPixels;

        for (const Lane& lane: lanes.lanes())
        {
            if (lane.samples.size() < 2)
            {
                continue;
            }

            const NodeId nodeId = incoming ? lane.endNodeId : lane.startNodeId;

            if (nodeId != m_selectedJunctionId)
            {
                continue;
            }

            const auto& endpoint = incoming ? lane.samples.back() : lane.samples.front();

            const auto screenPosition = RoadEditor::worldToScreen(endpoint.position, viewportSize, camera);

            const float distance = aiko::math::distanceSquared(mousePosition, screenPosition);

            if (distance <= closestDistance)
            {
                closestDistance = distance;
                closest         = lane.id;
            }
        }

        return closest;
    }

    void LaneConnectionEditor::toggleConnection(const RoadLayout& layout, const LaneNetwork& lanes, TrafficManager& traffic, const LaneConnectionSettings& settings, const LaneId& target)
    {
        if (!m_selectedIncomingLane)
        {
            return;
        }

        const Lane* from = lanes.getLane(*m_selectedIncomingLane);

        const Lane* to = lanes.getLane(target);

        const RoadJunctionGeometry* junction = findJunction(layout, m_selectedJunctionId);

        if (from == nullptr || to == nullptr || junction == nullptr)
        {
            return;
        }

        const LaneConnectionId id{.from = from->id, .to = to->id};

        if (traffic.hasConnection(m_selectedJunctionId, id))
        {
            traffic.removeConnection(m_selectedJunctionId, id);
            m_statusMessage = "Connection removed";

            return;
        }

        const auto candidate = LaneConnectionBuilder::buildManualConnection(*from, *to, *junction, settings);

        if (!candidate)
        {
            m_statusMessage = "Invalid connection geometry";

            return;
        }

        if (traffic.addConnection(m_selectedJunctionId, id))
        {
            m_statusMessage = "Connection added";
        }
    }

    void LaneConnectionEditor::clearSelection()
    {
        m_selectedJunctionId = InvalidNodeId;
        m_hoveredJunctionId  = InvalidNodeId;

        m_selectedIncomingLane.reset();
        m_hoveredIncomingLane.reset();
        m_hoveredOutgoingLane.reset();

        m_statusMessage.clear();
    }

    void LaneConnectionEditor::update(const aiko::InputContext& input, const RoadNetwork& roads, const RoadLayout& layout, const LaneNetwork& lanes, TrafficManager& traffic, const LaneConnectionSettings& settings, const aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        m_hoveredJunctionId = InvalidNodeId;
        m_hoveredIncomingLane.reset();
        m_hoveredOutgoingLane.reset();

        if (m_selectedJunctionId != InvalidNodeId && roads.getNode(m_selectedJunctionId) == nullptr)
        {
            clearSelection();
        }

        if (m_selectedIncomingLane)
        {
            const Lane* lane = lanes.getLane(*m_selectedIncomingLane);

            if (lane == nullptr || lane->endNodeId != m_selectedJunctionId)
            {
                m_selectedIncomingLane.reset();
            }
        }

        if (viewportSize.x <= 0 || viewportSize.y <= 0 || !std::isfinite(camera.position.z) || camera.position.z <= 0.0f)
        {
            return;
        }

        if (ImGui::GetIO().WantCaptureMouse)
        {
            return;
        }

        if (input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE) || input.getMouseScrollDelta().y != 0.0f)
        {
            return;
        }

        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_RIGHT))
        {
            if (m_selectedIncomingLane)
            {
                m_selectedIncomingLane.reset();
                m_statusMessage.clear();
            }
            else
            {
                clearSelection();
            }

            return;
        }

        const auto mousePosition = input.getMouseFramebufferPosition();

        m_hoveredJunctionId = findHoveredJunction(roads, layout, mousePosition, camera, viewportSize);

        if (m_selectedJunctionId != InvalidNodeId)
        {
            m_hoveredIncomingLane = findHoveredLane(lanes, mousePosition, camera, viewportSize, true);

            if (m_selectedIncomingLane)
            {
                m_hoveredOutgoingLane = findHoveredLane(lanes, mousePosition, camera, viewportSize, false);
            }
        }

        if (!input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            return;
        }

        // Outgoing endpoints take priority when a source is selected.
        if (m_selectedIncomingLane && m_hoveredOutgoingLane)
        {
            toggleConnection(layout, lanes, traffic, settings, *m_hoveredOutgoingLane);

            return;
        }

        if (m_hoveredIncomingLane)
        {
            m_selectedIncomingLane = m_hoveredIncomingLane;

            m_statusMessage.clear();

            return;
        }

        if (m_hoveredJunctionId != InvalidNodeId)
        {
            if (m_selectedJunctionId != m_hoveredJunctionId)
            {
                m_selectedJunctionId = m_hoveredJunctionId;

                m_selectedIncomingLane.reset();

                m_statusMessage.clear();
            }

            return;
        }
    }

    void LaneConnectionEditor::renderJunctionHighlight(aiko::RenderContext& ctx, const RoadJunctionGeometry& junction) const
    {
        for (const auto& triangle: junction.triangles)
        {
            ctx.drawTriangle(toPosition(triangle[0], HighlightDepth), toPosition(triangle[1], HighlightDepth), toPosition(triangle[2], HighlightDepth), JunctionColor);
        }

        for (const auto& corner: junction.corners)
        {
            for (size_t i = 1; i < corner.size(); ++i)
            {
                ctx.drawLine(toPosition(corner[i - 1], HighlightDepth + 0.001f),

                             toPosition(corner[i], HighlightDepth + 0.001f),

                             ManualColor);
            }
        }
    }
    void LaneConnectionEditor::renderConnections(aiko::RenderContext& ctx, const LaneNetwork& lanes) const
    {
        for (const LaneConnection& connection: lanes.connections())
        {
            if (connection.nodeId != m_selectedJunctionId || connection.samples.size() < 2)
            {
                continue;
            }

            const bool selected = m_selectedIncomingLane && connection.id.from == *m_selectedIncomingLane;

            const bool inactive = m_selectedIncomingLane && !selected;

            const aiko::Color color = inactive ? InactiveColor : EnabledColor;

            const float depth = selected ? ConnectionDepth + 0.001f : ConnectionDepth;

            for (size_t i = 1; i < connection.samples.size(); ++i)
            {
                ctx.drawLine(toPosition(connection.samples[i - 1].position, depth), toPosition(connection.samples[i].position, depth), color);
            }
        }
    }

    void LaneConnectionEditor::renderEndpoints(aiko::RenderContext& ctx, const LaneNetwork& lanes, const TrafficManager& traffic) const
    {
        constexpr aiko::Color InvalidColor = {0.85f, 0.45f, 0.95f, 1.0f};

        for (const Lane& lane: lanes.lanes())
        {
            if (lane.samples.size() < 2)
            {
                continue;
            }

            const bool incoming = lane.endNodeId == m_selectedJunctionId;

            const bool outgoing = lane.startNodeId == m_selectedJunctionId;

            if (incoming)
            {
                const bool selected = m_selectedIncomingLane && lane.id == *m_selectedIncomingLane;

                const bool hovered = m_hoveredIncomingLane && lane.id == *m_hoveredIncomingLane;

                const aiko::Color color = selected ? aiko::YELLOW : IncomingColor;

                const float size = selected ? m_endpointSize * 1.6f : hovered ? m_endpointSize * 1.3f : m_endpointSize;

                ctx.drawCircle(toPosition(lane.samples.back().position, EndpointDepth), {size}, CircleResolution, color);
            }

            if (outgoing)
            {
                aiko::Color color = OutgoingColor;

                if (m_selectedIncomingLane)
                {
                    const LaneConnectionId id{.from = *m_selectedIncomingLane, .to = lane.id};

                    const bool stored = traffic.hasConnection(m_selectedJunctionId, id);

                    const bool resolved = lanes.getConnection(id) != nullptr;

                    if (stored)
                    {
                        color = resolved ? EnabledColor : InvalidColor;
                    }
                }

                const bool hovered = m_hoveredOutgoingLane && lane.id == *m_hoveredOutgoingLane;

                const float size = hovered ? m_endpointSize * 1.4f : m_endpointSize;

                ctx.drawCircle(toPosition(lane.samples.front().position, EndpointDepth), {size}, CircleResolution, color);
            }
        }
    }

    void LaneConnectionEditor::renderLaneHighlight(aiko::RenderContext& ctx, const Lane& lane, const aiko::Color& color, float depth)
    {
        if (lane.samples.size() < 2)
        {
            return;
        }

        const float halfWidth = lane.width * 0.48f;

        for (size_t i = 1; i < lane.samples.size(); ++i)
        {
            const auto& a = lane.samples[i - 1];
            const auto& b = lane.samples[i];

            const aiko::vec2 normalA = {-a.tangent.y, a.tangent.x};

            const aiko::vec2 normalB = {-b.tangent.y, b.tangent.x};

            const auto leftA  = a.position + normalA * halfWidth;
            const auto rightA = a.position - normalA * halfWidth;

            const auto leftB  = b.position + normalB * halfWidth;
            const auto rightB = b.position - normalB * halfWidth;

            ctx.drawTriangle(toPosition(leftA, depth), toPosition(rightA, depth), toPosition(leftB, depth), color);

            ctx.drawTriangle(toPosition(rightA, depth), toPosition(rightB, depth), toPosition(leftB, depth), color);
        }
    }

    void LaneConnectionEditor::renderLaneHighlights(aiko::RenderContext& ctx, const LaneNetwork& lanes, const TrafficManager& traffic) const
    {
        for (const Lane& lane: lanes.lanes())
        {
            if (lane.samples.size() < 2)
            {
                continue;
            }

            const bool selected = m_selectedIncomingLane && lane.id == *m_selectedIncomingLane;

            const bool hoveredIncoming = m_hoveredIncomingLane && lane.id == *m_hoveredIncomingLane;

            const bool hoveredOutgoing = m_hoveredOutgoingLane && lane.id == *m_hoveredOutgoingLane;

            if (selected)
            {
                renderLaneHighlight(ctx, lane, SelectedLaneHighlight, LaneHighlightDepth);

                continue;
            }

            if (hoveredOutgoing)
            {
                renderLaneHighlight(ctx, lane, TargetLaneHighlight, LaneHighlightDepth);

                continue;
            }

            if (hoveredIncoming && !m_hoveredOutgoingLane)
            {
                renderLaneHighlight(ctx, lane, HoveredLaneHighlight, LaneHighlightDepth);

                continue;
            }

            if (!m_selectedIncomingLane || lane.startNodeId != m_selectedJunctionId)
            {
                continue;
            }

            const LaneConnectionId id{.from = *m_selectedIncomingLane, .to = lane.id};

            if (traffic.hasConnection(m_selectedJunctionId, id) && lanes.getConnection(id) != nullptr)
            {
                renderLaneHighlight(ctx, lane, ConnectedLaneHighlight, LaneHighlightDepth);
            }
        }
    }

    void LaneConnectionEditor::renderConnectionPreview(aiko::RenderContext& ctx, const RoadJunctionGeometry& junction, const LaneNetwork& lanes, const TrafficManager& traffic, const LaneConnectionSettings& settings) const
    {
        if (!m_selectedIncomingLane || !m_hoveredOutgoingLane)
        {
            return;
        }

        const Lane* from = lanes.getLane(*m_selectedIncomingLane);
        const Lane* to   = lanes.getLane(*m_hoveredOutgoingLane);

        if (from == nullptr || to == nullptr)
        {
            return;
        }

        const LaneConnectionId id{.from = from->id, .to = to->id};

        const LaneConnection* existing = lanes.getConnection(id);

        const bool currentlyEnabled = traffic.hasConnection(m_selectedJunctionId, id);

        std::optional<LaneConnection> candidate;

        if (existing == nullptr)
        {
            candidate = LaneConnectionBuilder::buildManualConnection(*from, *to, junction, settings);
        }

        const LaneConnection* preview = existing != nullptr ? existing : candidate ? &*candidate : nullptr;

        if (preview == nullptr)
        {
            constexpr aiko::Color InvalidColor = {0.85f, 0.45f, 0.95f, 1.0f};

            ctx.drawCircle(toPosition(to->samples.front().position, PreviewDepth), {m_endpointSize * 2.0f}, CircleResolution, InvalidColor);

            return;
        }

        const aiko::Color color = currentlyEnabled ? DisabledColor : EnabledColor;

        const aiko::Color shadowColor = currentlyEnabled ? aiko::Color{0.95f, 0.25f, 0.25f, 0.25f} : aiko::Color{0.25f, 0.90f, 0.45f, 0.25f};

        constexpr float HalfWidth = 0.35f;

        for (size_t i = 1; i < preview->samples.size(); ++i)
        {
            const auto& a = preview->samples[i - 1];
            const auto& b = preview->samples[i];

            const aiko::vec2 normalA = {-a.tangent.y, a.tangent.x};
            const aiko::vec2 normalB = {-b.tangent.y, b.tangent.x};

            const auto leftA  = a.position + normalA * HalfWidth;
            const auto rightA = a.position - normalA * HalfWidth;

            const auto leftB  = b.position + normalB * HalfWidth;
            const auto rightB = b.position - normalB * HalfWidth;

            ctx.drawTriangle(toPosition(leftA, PreviewDepth), toPosition(rightA, PreviewDepth), toPosition(leftB, PreviewDepth), shadowColor);

            ctx.drawTriangle(toPosition(rightA, PreviewDepth), toPosition(rightB, PreviewDepth), toPosition(leftB, PreviewDepth), shadowColor);

            ctx.drawLine(toPosition(a.position, PreviewDepth + 0.001f), toPosition(b.position, PreviewDepth + 0.001f), color);
        }
    }

    void LaneConnectionEditor::render(aiko::RenderContext& ctx, const RoadNetwork& roads, const RoadLayout& layout, const LaneNetwork& lanes, const TrafficManager& traffic, const LaneConnectionSettings& settings) const
    {
        constexpr float NodeDepth = 0.12f;

        constexpr aiko::Color NodeColor = {0.65f, 0.70f, 0.75f, 1.0f};

        for (const RoadJunctionGeometry& junction: layout.junctions)
        {
            const RoadNode* node = roads.getNode(junction.nodeId);

            if (node == nullptr)
            {
                continue;
            }

            const bool selected = junction.nodeId == m_selectedJunctionId;

            const bool hovered = junction.nodeId == m_hoveredJunctionId;

            const aiko::Color color = selected ? aiko::YELLOW : hovered ? aiko::CYAN : NodeColor;

            const float size = selected || hovered ? 0.85f : 0.5f;

            ctx.drawCircle(toPosition(node->position, NodeDepth), {size}, CircleResolution, color);
        }

        const RoadJunctionGeometry* junction = findJunction(layout, m_selectedJunctionId);

        if (junction == nullptr)
        {
            return;
        }

        renderJunctionHighlight(ctx, *junction);

        renderLaneHighlights(ctx, lanes, traffic);

        renderConnections(ctx, lanes);

        renderConnectionPreview(ctx, *junction, lanes, traffic, settings);

        renderEndpoints(ctx, lanes, traffic);
    }

    void LaneConnectionEditor::renderImgui(const LaneNetwork& lanes, TrafficManager& traffic)
    {
        if (!ImGui::Begin("Traffic Manager"))
        {
            ImGui::End();
            return;
        }

        ImGui::TextDisabled("Left click: Select / Toggle");
        ImGui::TextDisabled("Right click: Cancel selection");
        ImGui::TextDisabled("Middle mouse: Pan");
        ImGui::TextDisabled("Mouse wheel: Zoom");

        ImGui::SeparatorText("Visualization");

        ImGui::SliderFloat("Junction Pick Radius", &m_junctionPickRadiusPixels, 4.0f, 40.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);

        ImGui::SliderFloat("Lane Pick Radius", &m_lanePickRadiusPixels, 4.0f, 30.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);

        ImGui::SliderFloat("Endpoint Size", &m_endpointSize, 0.15f, 1.5f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);

        ImGui::SeparatorText("Network");

        ImGui::Text("Lanes: %zu", lanes.lanes().size());
        ImGui::Text("Connections: %zu", lanes.connections().size());
        ImGui::Text("Junctions: %zu", traffic.junctions().size());

        if (m_selectedJunctionId == InvalidNodeId)
        {
            ImGui::Separator();
            ImGui::TextDisabled("Select a junction to edit its connections.");

            ImGui::End();
            return;
        }

        ImGui::SeparatorText("Selected Junction");

        ImGui::Text("Node ID: %u", m_selectedJunctionId);

        size_t incomingCount = 0;
        size_t outgoingCount = 0;
        size_t resolvedCount = 0;

        for (const Lane& lane: lanes.lanes())
        {
            if (lane.endNodeId == m_selectedJunctionId)
            {
                ++incomingCount;
            }

            if (lane.startNodeId == m_selectedJunctionId)
            {
                ++outgoingCount;
            }
        }

        for (const LaneConnection& connection: lanes.connections())
        {
            if (connection.nodeId == m_selectedJunctionId)
            {
                ++resolvedCount;
            }
        }

        const JunctionConnections* junction = traffic.getJunction(m_selectedJunctionId);

        const size_t storedCount = junction != nullptr ? junction->connections.size() : 0;

        ImGui::Text("Incoming Lanes: %zu", incomingCount);
        ImGui::Text("Outgoing Lanes: %zu", outgoingCount);
        ImGui::Text("Configured Connections: %zu", storedCount);
        if (junction)
        {
            ImGui::Text("Mode: %s", junction->automatic ? "Automatic + overrides" : "Manual only");
            ImGui::Text("Overrides: +%zu / -%zu", junction->enabledOverrides.size(), junction->disabledOverrides.size());
        }
        ImGui::Text("Resolved Connections: %zu", resolvedCount);

        if (storedCount > resolvedCount)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.45f, 0.25f, 1.0f), "Invalid Connections: %zu", storedCount - resolvedCount);
        }

        if (m_selectedIncomingLane)
        {
            ImGui::SeparatorText("Selected Incoming Lane");

            const LaneId id = *m_selectedIncomingLane;

            ImGui::Text("Segment: %u", id.segmentId);
            ImGui::Text("Direction: %s", directionName(id.direction));
            ImGui::Text("Lane: %u", id.index);

            ImGui::SeparatorText("Destinations");

            for (const Lane& target: lanes.lanes())
            {
                if (target.startNodeId != m_selectedJunctionId)
                {
                    continue;
                }

                const LaneConnectionId connectionId{.from = id, .to = target.id};

                const bool stored = traffic.hasConnection(m_selectedJunctionId, connectionId);

                const bool resolved = lanes.getConnection(connectionId) != nullptr;

                const char* status = "Not connected";
                ImVec4 color(0.65f, 0.65f, 0.65f, 1.0f);

                if (stored)
                {
                    if (resolved)
                    {
                        status = "Connected";
                        color  = ImVec4(0.25f, 0.90f, 0.45f, 1.0f);
                    }
                    else
                    {
                        status = "Invalid Geometry";
                        color  = ImVec4(0.85f, 0.45f, 0.95f, 1.0f);
                    }
                }

                ImGui::Text("S%u / %s / L%u", target.id.segmentId, directionName(target.id.direction), target.id.index);

                ImGui::SameLine();
                ImGui::TextColored(color, "%s", status);
            }

            if (ImGui::Button("Deselect Lane"))
            {
                m_selectedIncomingLane.reset();
                m_hoveredOutgoingLane.reset();
            }
        }

        ImGui::SeparatorText("Junction Connections");

        if (ImGui::Button("Clear Junction"))
        {
            if (traffic.clearJunction(m_selectedJunctionId))
            {
                m_selectedIncomingLane.reset();
                m_hoveredOutgoingLane.reset();

                m_statusMessage = "Junction cleared; automatic connections disabled";
            }
        }

        ImGui::SameLine();

        if (ImGui::Button("Reset to automatic"))
        {
            traffic.regenerateJunction(m_selectedJunctionId);

            m_selectedIncomingLane.reset();
            m_hoveredOutgoingLane.reset();

            m_statusMessage = "Junction regeneration requested";
        }

        if (ImGui::Button("Deselect Junction"))
        {
            clearSelection();
        }

        if (!m_statusMessage.empty())
        {
            ImGui::Separator();
            ImGui::TextWrapped("%s", m_statusMessage.c_str());
        }

        ImGui::End();
    }

}
