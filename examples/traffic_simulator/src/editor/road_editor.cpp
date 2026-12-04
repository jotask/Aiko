#include "road_editor.h"

#include "road/road_geometry_builder.h"

#include <layers/contexts/render_context.h>
#include <layers/contexts/input_context.h>
#include <models/camera.h>

#include <imgui.h>
#include <algorithm>
#include <cmath>

namespace ts
{

    void RoadEditor::update(
        const aiko::InputContext& input,
        RoadNetwork& network,
        const aiko::Camera& camera,
        aiko::ivec2 viewportSize)
    {
        m_mouseWorldValid = false;

        if (m_settings.mode != RoadEditorMode::CreateRoad)
        {
            cancelConstruction();
        }

        if (m_settings.mode != RoadEditorMode::Select)
        {
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
        }

        if (viewportSize.x <= 0 ||
            viewportSize.y <= 0 ||
            !std::isfinite(camera.position.z) ||
            std::abs(camera.position.z) <= 0.0f)
        {
            m_hoveredNodeId = InvalidNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
            m_constructionEnd.reset();

            return;
        }

        const aiko::vec2 mouseScreenPosition =
            input.getMouseFramebufferPosition();

        m_mouseWorldPosition = screenToWorld(
            mouseScreenPosition,
            viewportSize,
            camera);

        m_mouseWorldValid =
            aiko::math::isfinite(m_mouseWorldPosition);

        if (!m_mouseWorldValid ||
            ImGui::GetIO().WantCaptureMouse)
        {
            m_hoveredNodeId = InvalidNodeId;
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;

            // Hide preview but retain construction start.
            m_constructionEnd.reset();

            return;
        }

        m_hoveredNodeId = findHoveredNode(
            network,
            mouseScreenPosition,
            camera,
            viewportSize);

        switch (m_settings.mode)
        {
            case RoadEditorMode::Select:
                updateSelection(
                    input, network, mouseScreenPosition);
                break;

            case RoadEditorMode::CreateRoad:
                updateConstruction(input, network);
                break;

            case RoadEditorMode::Delete:
                // Implement in the next step.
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

        if (ImGui::CollapsingHeader("Construction", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Checkbox("Continuous Construction", &m_settings.continuousConstruction);
            ImGui::SliderFloat("Minimum Road Length", &m_settings.minimumRoadLength, 0.1f, 20.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Show Road Preview", &m_settings.showRoadPreview);
            ImGui::Checkbox("Show Preview Dimensions", &m_settings.showPreviewDimensions);

            if (m_constructionStart.has_value())
            {
                ImGui::Separator();
                ImGui::TextColored(ImVec4(0.9f, 0.8f, 0.3f, 1.0f), "Construction active");

                if (m_settings.showPreviewDimensions && m_constructionEnd.has_value())
                {
                    const float length = aiko::math::length(m_constructionEnd->position - m_constructionStart->position);
                    ImGui::Text("Length: %.2f m", length);
                    ImGui::Text("Width: %.2f m", m_settings.roadProfile.totalWidth());
                }

                if (ImGui::Button("Cancel Construction"))
                {
                    cancelConstruction();
                }
            }

            ImGui::Separator();

            ImGui::TextDisabled("Left Click: Build road");
            ImGui::TextDisabled("Right Click: Cancel construction");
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

    void RoadEditor::render(aiko::RenderContext& ctx, const RoadNetwork& network)
    {
        constexpr float OverlayDepth = 0.03f;
        constexpr uint32_t Resolution = 24;

        if (m_settings.mode == RoadEditorMode::CreateRoad)
        {
            if (m_settings.showRoadPreview)
            {
                renderConstructionPreview(ctx, network);
            }

            return;
        }

        if (const RoadNode* hovered = network.getNode(m_hoveredNodeId))
        {
            ctx.drawCircle({     hovered->position.x,     hovered->position.y,     OverlayDepth }, {0.65f}, Resolution, aiko::CYAN);
        }

        if (const RoadNode* selected = network.getNode(m_selectedNodeId))
        {
            ctx.drawCircle({ selected->position.x, selected->position.y, OverlayDepth + 0.01f }, {0.8f}, Resolution, aiko::YELLOW);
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

    void RoadEditor::updateConstruction(const aiko::InputContext& input, RoadNetwork& network)
    {
        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_RIGHT))
        {
            cancelConstruction();
            return;
        }

        m_constructionEnd = resolveConstructionPoint(network, m_mouseWorldPosition);

        if (!input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            return;
        }

        // First click: choose the starting point.
        if (!m_constructionStart.has_value())
        {
            m_constructionStart = m_constructionEnd;
            return;
        }

        // Second click: attempt to create the road.
        commitConstruction(network);
    }

    RoadConstructionPoint RoadEditor::resolveConstructionPoint(const RoadNetwork& network, aiko::vec2 position) const
    {
        // Directly hovering an existing node.
        if (const RoadNode* node = network.getNode(m_hoveredNodeId))
        {
            return {
                .position = node->position,
                .nodeId = node->id
            };
        }

        // Snap to nearby nodes.
        if (m_settings.nodeSnapEnabled)
        {
            const RoadNode* closestNode = nullptr;

            float closestDistanceSquared = m_settings.nodeSnapDistance * m_settings.nodeSnapDistance;

            for (const RoadNode& node : network.nodes())
            {
                const float distanceSquared = aiko::math::distanceSquared(position, node.position);
                if (distanceSquared <= closestDistanceSquared)
                {
                    closestDistanceSquared = distanceSquared;
                    closestNode = &node;
                }
            }

            if (closestNode != nullptr)
            {
                return {
                    .position = closestNode->position,
                    .nodeId = closestNode->id
                };
            }
        }

        // Propose a new node.
        return {
            .position = snapToGrid(position),
            .nodeId = InvalidNodeId
        };
    }

    bool RoadEditor::commitConstruction(RoadNetwork& network)
    {
        if (!isConstructionValid(network))
        {
            return false;
        }

        const RoadConstructionPoint start = *m_constructionStart;
        const RoadConstructionPoint end = *m_constructionEnd;

        NodeId startId = start.nodeId;
        NodeId endId = end.nodeId;

        const bool createStart = startId == InvalidNodeId;
        const bool createEnd = endId == InvalidNodeId;

        // Create starting node if necessary.
        if (createStart)
        {
            startId = network.addNode(start.position);

            if (startId == InvalidNodeId)
            {
                return false;
            }
        }

        // Create ending node if necessary.
        if (createEnd)
        {
            endId = network.addNode(end.position);

            if (endId == InvalidNodeId)
            {
                if (createStart)
                {
                    network.removeNode(startId);
                }

                return false;
            }
        }

        const SegmentId segmentId = network.addSegment(startId, endId, m_settings.roadProfile);

        // Roll back newly created nodes if construction failed.
        if (segmentId == InvalidSegmentId)
        {
            if (createEnd)
            {
                network.removeNode(endId);
            }

            if (createStart)
            {
                network.removeNode(startId);
            }

            return false;
        }

        if (m_settings.continuousConstruction)
        {
            m_constructionStart = RoadConstructionPoint{
                .position = end.position,
                .nodeId = endId
            };

            m_constructionEnd.reset();
        }
        else
        {
            cancelConstruction();
        }

        return true;
    }

    void RoadEditor::cancelConstruction()
    {
        m_constructionStart.reset();
        m_constructionEnd.reset();
    }

    bool RoadEditor::isConstructionValid(const RoadNetwork& network) const
    {
        if (!m_constructionStart.has_value() || !m_constructionEnd.has_value())
        {
            return false;
        }

        const RoadConstructionPoint& start = *m_constructionStart;
        const RoadConstructionPoint& end = *m_constructionEnd;

        if (!m_settings.roadProfile.isValid())
        {
            return false;
        }

        if (!aiko::math::isfinite(start.position) || !aiko::math::isfinite(end.position))
        {
            return false;
        }

        if (start.nodeId != InvalidNodeId && network.getNode(start.nodeId) == nullptr)
        {
            return false;
        }

        if (end.nodeId != InvalidNodeId && network.getNode(end.nodeId) == nullptr)
        {
            return false;
        }

        if (start.nodeId != InvalidNodeId && start.nodeId == end.nodeId)
        {
            return false;
        }

        if (!std::isfinite(m_settings.minimumRoadLength))
        {
            return false;
        }

        const float minimumLength = std::max(m_settings.minimumRoadLength, MinSegmentLength);

        const float distanceSquared = aiko::math::distanceSquared(start.position, end.position);

        if (!std::isfinite(distanceSquared) || distanceSquared < minimumLength * minimumLength)
        {
            return false;
        }

        // Prevent duplicate road connections.
        if (start.nodeId != InvalidNodeId && end.nodeId != InvalidNodeId)
        {
            for (const RoadSegment& segment : network.segments())
            {
                const bool sameDirection = segment.startId == start.nodeId && segment.endId == end.nodeId;
                const bool oppositeDirection = segment.startId == end.nodeId && segment.endId == start.nodeId;

                if (sameDirection || oppositeDirection)
                {
                    return false;
                }
            }
        }

        return RoadGeometryBuilder::build(start.position, end.position, m_settings.roadProfile).has_value();
    }

    void RoadEditor::renderConstructionPreview(aiko::RenderContext& ctx, const RoadNetwork& network) const
    {
        constexpr float SurfaceDepth = 0.025f;
        constexpr float OutlineDepth = 0.026f;
        constexpr float PointDepth = 0.05f;

        constexpr float PointSize = 0.65f;
        constexpr uint32_t PointResolution = 24;

        constexpr aiko::Color ValidSurfaceColor = {0.22f, 0.60f, 0.77f, 0.25f};
        constexpr aiko::Color ValidOutlineColor = {0.38f, 0.77f, 0.94f, 1.0f};
        constexpr aiko::Color InvalidSurfaceColor = {0.89f, 0.34f, 0.34f, 0.35f};
        constexpr aiko::Color InvalidOutlineColor ={0.89f, 0.34f, 0.34f, 1.0f};

        const auto toRenderPosition = [](aiko::vec2 position, float depth) -> aiko::vec3
        {
            return {position.x, position.y, depth};
        };

        // Highlight the construction start.
        if (m_constructionStart.has_value())
        {
            ctx.drawCircle(toRenderPosition(m_constructionStart->position, PointDepth), {PointSize}, PointResolution, aiko::YELLOW);
        }

        if (!m_constructionEnd.has_value())
        {
            return;
        }

        // Before the first click, only preview the endpoint.
        if (!m_constructionStart.has_value())
        {
            ctx.drawCircle(toRenderPosition(m_constructionEnd->position, PointDepth), {PointSize}, PointResolution, ValidOutlineColor);
            return;
        }

        const bool valid = isConstructionValid(network);

        const aiko::Color surfaceColor = valid ? ValidSurfaceColor : InvalidSurfaceColor;
        const aiko::Color outlineColor = valid ? ValidOutlineColor : InvalidOutlineColor;

        ctx.drawCircle(toRenderPosition(m_constructionEnd->position, PointDepth),{PointSize}, PointResolution, outlineColor);

        const auto geometry = RoadGeometryBuilder::build(m_constructionStart->position, m_constructionEnd->position, m_settings.roadProfile);

        if (!geometry.has_value())
        {
            return;
        }

        // Surface.
        ctx.drawTriangle(
            toRenderPosition(geometry->startLeft, SurfaceDepth),
            toRenderPosition(geometry->endLeft, SurfaceDepth),
            toRenderPosition(geometry->startRight, SurfaceDepth),
            surfaceColor);

        ctx.drawTriangle(
            toRenderPosition(geometry->endLeft, SurfaceDepth),
            toRenderPosition(geometry->endRight, SurfaceDepth),
            toRenderPosition(geometry->startRight, SurfaceDepth),
            surfaceColor);

        // Road boundaries.
        const auto startLeft = toRenderPosition(geometry->startLeft, OutlineDepth);
        const auto startRight = toRenderPosition(geometry->startRight, OutlineDepth);
        const auto endLeft = toRenderPosition(geometry->endLeft, OutlineDepth);
        const auto endRight = toRenderPosition(geometry->endRight, OutlineDepth);

        ctx.drawLine(startLeft, endLeft, outlineColor);
        ctx.drawLine(startRight, endRight, outlineColor);
        ctx.drawLine(startLeft, startRight, outlineColor);
        ctx.drawLine(endLeft, endRight, outlineColor);

        // Centerline.
        ctx.drawLine(toRenderPosition(geometry->start, OutlineDepth), toRenderPosition(geometry->end, OutlineDepth), outlineColor);
    }
}
