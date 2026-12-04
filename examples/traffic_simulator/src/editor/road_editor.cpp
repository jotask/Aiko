#include "road_editor.h"

#include <layers/contexts/render_context.h>
#include <layers/contexts/input_context.h>
#include <models/camera.h>

#include <imgui.h>

#include <cmath>
#include <algorithm>

namespace ts
{

    void RoadEditor::update(const aiko::InputContext& input, RoadNetwork& network, const aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        m_mouseWorldValid = false;

        if (viewportSize.x <= 0 || viewportSize.y <= 0 || !std::isfinite(camera.position.z) || std::abs(camera.position.z) <= 0.0f)
        {
            m_hoveredNodeId = InvalidNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
            return;
        }

        const aiko::vec2 mouseScreenPosition = input.getMouseFramebufferPosition();

        m_mouseWorldPosition = screenToWorld(mouseScreenPosition, viewportSize, camera);

        m_mouseWorldValid = aiko::math::isfinite(m_mouseWorldPosition);

        if (!m_mouseWorldValid)
        {
            m_hoveredNodeId = InvalidNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
            return;
        }

        if (ImGui::GetIO().WantCaptureMouse)
        {
            m_hoveredNodeId = InvalidNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
            return;
        }

        m_hoveredNodeId = findHoveredNode(network, mouseScreenPosition, camera, viewportSize);

        switch (m_settings.mode)
        {
            case RoadEditorMode::Select: updateSelection(input, network, mouseScreenPosition);break;

            case RoadEditorMode::CreateRoad:
            case RoadEditorMode::Delete:
                m_draggedNodeId = InvalidNodeId;
                m_isDragging = false;
                break;
        }
    }

    void RoadEditor::renderImgui()
    {
        if (ImGui::Begin("Road Editor") == false)
        {
            ImGui::End();
            return;
        }

        ImGui::Text("Mouse World: %.2f, %.2f", m_mouseWorldPosition.x, m_mouseWorldPosition.y);
        ImGui::Text("Hovered Node: %u", m_hoveredNodeId);
        ImGui::Text("Selected Node: %u", m_selectedNodeId);
        ImGui::Text("Dragged Node: %u", m_draggedNodeId);
        ImGui::Text("Dragging: %s", m_isDragging ? "Yes" : "No");

        if (ImGui::CollapsingHeader("Tools", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::RadioButton("Select / Move", m_settings.mode == RoadEditorMode::Select))
            {
                m_settings.mode = RoadEditorMode::Select;
            }
            if (ImGui::RadioButton("Create Road", m_settings.mode == RoadEditorMode::CreateRoad))
            {
                m_settings.mode = RoadEditorMode::CreateRoad;
            }
            if (ImGui::RadioButton("Delete", m_settings.mode == RoadEditorMode::Delete))
            {
                m_settings.mode = RoadEditorMode::Delete;
            }
        }

        if (ImGui::CollapsingHeader("Road Profile", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RoadProfile profile = m_settings.roadProfile;

            int forward = static_cast<int>(profile.forwardLaneCount);
            int backward = static_cast<int>(profile.backwardLaneCount);

            ImGui::SliderInt("Forward Lanes", &forward, 0, 6);
            ImGui::SliderInt("Backward Lanes", &backward, 0, 6);

            profile.forwardLaneCount = static_cast<uint32_t>(forward);
            profile.backwardLaneCount = static_cast<uint32_t>(backward);

            ImGui::SliderFloat("Lane Width", &profile.laneWidth, 2.0f, 5.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Shoulder Width", &profile.shoulderWidth,0.0f, 3.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);

            if (profile.isValid())
            {
                m_settings.roadProfile = profile;
            }

            ImGui::Separator();

            ImGui::Text("Total Lanes: %u", m_settings.roadProfile.laneCount());
            ImGui::Text("Total Width: %.2f m", m_settings.roadProfile.totalWidth());
        }

        if (ImGui::CollapsingHeader("Interaction", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Checkbox("Snap to Grid", &m_settings.snapToGrid);

            if (m_settings.snapToGrid)
            {

            }

            ImGui::Checkbox("Snap to Nodes", &m_settings.nodeSnapEnabled);

            if (m_settings.nodeSnapEnabled)
            {
                ImGui::SliderFloat("Snap Distance", &m_settings.nodeSnapDistance, 0.1f, 5.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            }

            ImGui::SliderFloat("Selection Radius", &m_settings.nodePickRadiusPixels, 3.0f, 30.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Drag Threshold", &m_settings.dragThresholdPixels, 0.0f, 15.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
        }

        if (ImGui::CollapsingHeader("Visualization", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Checkbox("Show Grid", &m_settings.showGrid);

            if (m_settings.showGrid)
            {

                ImGui::SliderFloat("Grid Size", &m_settings.gridSize, 0.25f, 10.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Grid Extent", &m_settings.gridExtent, 10.0f, 100.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);

                int interval = static_cast<int>(m_settings.majorGridInterval);
                if (ImGui::SliderInt("Major Grid Interval", &interval, 2, 10), ImGuiSliderFlags_AlwaysClamp)
                {
                    m_settings.majorGridInterval = static_cast<uint32_t>(interval);
                }

                ImGui::Checkbox( "Show Grid Axes", &m_settings.showGridAxes);
            }

            ImGui::Checkbox("Show Nodes", &m_settings.renderSettings.showNodes);
            ImGui::Checkbox("Show Lane Markings", &m_settings.renderSettings.showLaneMarkings);
            ImGui::Checkbox("Show Direction Arrows", &m_settings.renderSettings.showDirectionArrows);
        }

        ImGui::End();
    }

    aiko::vec2 RoadEditor::screenToWorld(aiko::vec2 screenPosition, aiko::ivec2 viewportSize, const aiko::Camera& camera)
    {
        const float aspectRatio = static_cast<float>(viewportSize.x) / static_cast<float>(viewportSize.y);

        const float halfHeight = std::tan(aiko::math::radians(camera.getFOV()) * 0.5f) * std::abs(camera.position.z);
        const float halfWidth = halfHeight * aspectRatio;

        const float normalizedX = (screenPosition.x / viewportSize.x) * 2.0f - 1.0f;
        const float normalizedY = 1.0f - (screenPosition.y / viewportSize.y) * 2.0f;

        return {
            camera.position.x + normalizedX * halfWidth,
            camera.position.y + normalizedY * halfHeight
        };
    }

    aiko::vec2 RoadEditor::worldToScreen(aiko::vec2 worldPosition, aiko::ivec2 viewportSize, const aiko::Camera& camera)
    {
        const float aspectRatio = static_cast<float>(viewportSize.x) / static_cast<float>(viewportSize.y);

        const float halfHeight = std::tan( aiko::math::radians(camera.getFOV()) * 0.5f ) * std::abs(camera.position.z);
        const float halfWidth = halfHeight * aspectRatio;

        const float normalizedX = (worldPosition.x - camera.position.x) / halfWidth;
        const float normalizedY = (worldPosition.y - camera.position.y) / halfHeight;

        return {
            (normalizedX + 1.0f) * 0.5f * viewportSize.x,
            (1.0f - normalizedY) * 0.5f * viewportSize.y
        };
    }

    void RoadEditor::updateSelection(const aiko::InputContext& input, RoadNetwork& network, aiko::vec2 mouseScreenPosition)
    {
        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            m_selectedNodeId = m_hoveredNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;

            const RoadNode* node =
                network.getNode(m_selectedNodeId);

            if (node != nullptr)
            {
                m_draggedNodeId = node->id;

                m_dragStartScreenPosition =
                    mouseScreenPosition;

                m_dragOffset =
                    node->position - m_mouseWorldPosition;
            }
        }

        if (!input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
            return;
        }

        if (m_draggedNodeId == InvalidNodeId)
        {
            return;
        }

        if (!m_isDragging)
        {
            const float distanceSquared = aiko::math::distanceSquared(mouseScreenPosition, m_dragStartScreenPosition);
            const float threshold = m_settings.dragThresholdPixels;

            if (distanceSquared >= threshold * threshold)
            {
                m_isDragging = true;
            }
        }

        if (m_isDragging)
        {
            const aiko::vec2 newPosition = snapToGrid(m_mouseWorldPosition + m_dragOffset);
            network.setPosition(m_draggedNodeId, newPosition);
        }
    }

    void RoadEditor::renderGrid(aiko::RenderContext& ctx) const
    {

        if (settings().showGrid == false)
        {
            return;
        }

        constexpr aiko::Color MinorColor = {0.12f, 0.12f, 0.12f, 1.0f};
        constexpr aiko::Color MajorColor = {0.22f, 0.22f, 0.22f, 1.0f};
        constexpr aiko::Color AxisXColor = {0.55f, 0.20f, 0.20f, 1.0f};
        constexpr aiko::Color AxisYColor = {0.20f, 0.55f, 0.20f, 1.0f};

        constexpr float GridDepth = -0.01f;

        const float spacing = m_settings.gridSize;
        const float extent = m_settings.gridExtent;

        if (!std::isfinite(spacing) || spacing <= 0.0f || !std::isfinite(extent) || extent <= 0.0f || m_settings.majorGridInterval == 0)
        {
            return;
        }

        const int count = static_cast<int>(std::floor(extent / spacing));
        const float actualExtent = count * spacing;

        for (int i = -count; i <= count; ++i)
        {
            const float position = i * spacing;
            const bool major = i % static_cast<int>( m_settings.majorGridInterval) == 0;
            const aiko::Color color = major ? MajorColor : MinorColor;
            const bool axis = i == 0 && m_settings.showGridAxes;

            // Vertical line (parallel to Y)
            ctx.drawLine({position, -actualExtent, GridDepth}, {position,  actualExtent, GridDepth}, axis ? AxisYColor : color);

            // Horizontal line (parallel to X)
            ctx.drawLine({-actualExtent, position, GridDepth}, { actualExtent, position, GridDepth}, axis ? AxisXColor : color);
        }
    }

    void RoadEditor::render(aiko::RenderContext& ctx, const RoadNetwork& network)
    {
        constexpr float OverlayDepth = 0.03f;
        constexpr uint32_t Resolution = 24;

        if (const RoadNode* hovered = network.getNode(m_hoveredNodeId))
        {
            ctx.drawCircle({hovered->position.x, hovered->position.y, OverlayDepth}, {0.65f}, Resolution, aiko::CYAN);
        }

        if (const RoadNode* selected = network.getNode(m_selectedNodeId))
        {
            ctx.drawCircle({selected->position.x,  selected->position.y,  OverlayDepth + 0.01f}, {0.8f}, Resolution, aiko::YELLOW);
        }
    }

    NodeId RoadEditor::findHoveredNode(const RoadNetwork& network, aiko::vec2 screenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const
    {
        NodeId closestNodeId = InvalidNodeId;

        float closestDistanceSquared = m_settings.nodePickRadiusPixels * m_settings.nodePickRadiusPixels;

        for (const RoadNode& node : network.nodes())
        {
            const aiko::vec2 nodeScreenPosition = worldToScreen(node.position, viewportSize, camera);

            const float distanceSquared = aiko::math::distanceSquared(nodeScreenPosition, screenPosition);

            if (distanceSquared <= closestDistanceSquared)
            {
                closestDistanceSquared = distanceSquared;
                closestNodeId = node.id;
            }
        }

        return closestNodeId;
    }

    aiko::vec2 RoadEditor::snapToGrid(aiko::vec2 position) const
    {
        const float spacing = m_settings.gridSize;

        if (!m_settings.snapToGrid || !std::isfinite(spacing) || spacing <= 0.0f)
        {
            return position;
        }

        return {
            std::round(position.x / spacing) * spacing,
            std::round(position.y / spacing) * spacing
        };
    }
}
