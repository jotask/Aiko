#include "road_editor.h"

#include "road/road_geometry_builder.h"

#include <layers/contexts/render_context.h>
#include <layers/contexts/input_context.h>
#include <models/camera.h>

#include <imgui.h>

#include <limits>
#include <algorithm>
#include <cmath>

namespace ts
{

    void RoadEditor::update(const aiko::InputContext& input, RoadNetwork& network, aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        m_mouseWorldValid = false;
        m_hoveredNodeId = InvalidNodeId;
        m_hoveredSegmentId = InvalidSegmentId;

        const auto resetDrag = [this]()
        {
            m_draggedNodeId = InvalidNodeId;
            m_isDragging = false;
        };

        if (m_settings.mode != RoadEditorMode::CreateRoad)
        {
            cancelConstruction();
        }

        if (m_settings.mode != RoadEditorMode::Select)
        {
            resetDrag();
        }

        if (viewportSize.x <= 0 || viewportSize.y <= 0 || !std::isfinite(camera.position.z) || camera.position.z <= 0.0f)
        {
            resetDrag();
            m_isPanning = false;
            m_constructionEnd.reset();
            return;
        }

        if (ImGui::GetIO().WantCaptureMouse)
        {
            resetDrag();
            m_isPanning = false;
            m_constructionEnd.reset();
            return;
        }

        const bool cameraInteraction = updateCamera(input, camera, viewportSize);

        const aiko::vec2 mouseScreenPosition = input.getMouseFramebufferPosition();

        m_mouseWorldPosition = screenToWorld(mouseScreenPosition, viewportSize, camera);

        m_mouseWorldValid = aiko::math::isfinite(m_mouseWorldPosition);

        if (!m_mouseWorldValid)
        {
            resetDrag();
            m_constructionEnd.reset();
            return;
        }

        if (cameraInteraction)
        {
            resetDrag();
            m_constructionEnd.reset();
            return;
        }

        m_hoveredNodeId = findHoveredNode(network, mouseScreenPosition, camera, viewportSize);

        switch (m_settings.mode)
        {
            case RoadEditorMode::Select:
            {
                updateSelection(input, network, mouseScreenPosition);
                break;
            }

            case RoadEditorMode::CreateRoad:
            {
                updateConstruction(input, network);
                break;
            }

            case RoadEditorMode::Delete:
            {
                if (m_hoveredNodeId == InvalidNodeId)
                {
                    m_hoveredSegmentId = findHoveredSegment(network, mouseScreenPosition, camera, viewportSize);
                }

                updateDeletion(input, network);
                break;
            }
        }
    }

    void RoadEditor::renderImgui(RoadNetwork& network)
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

        if (ImGui::CollapsingHeader("Camera"))
        {
            ImGui::SliderFloat("Pan Speed", &m_settings.cameraPanSpeed, 0.1f, 3.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Zoom Speed", &m_settings.cameraZoomSpeed, 0.01f, 0.5f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Minimum Zoom Distance", &m_settings.cameraMinZoom, 1.0f, 50.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Maximum Zoom Distance", &m_settings.cameraMaxZoom, 50.0f, 500.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Zoom to Cursor", &m_settings.zoomToCursor);

            ImGui::Separator();

            ImGui::TextDisabled("Middle Mouse: Pan");
            ImGui::TextDisabled("Mouse Wheel: Zoom");
        }

        if (ImGui::CollapsingHeader("Deletion"))
        {
            ImGui::SliderFloat("Road Pick Tolerance", &m_settings.segmentPickTolerancePixels, 0.0f, 20.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
            ImGui::TextDisabled("Deleting a node removes connected roads.");
        }

        if (ImGui::CollapsingHeader(
        "Network", ImGuiTreeNodeFlags_DefaultOpen))
        {
            ImGui::Text("Nodes: %zu", network.nodes().size());
            ImGui::Text("Segments: %zu", network.segments().size());

            ImGui::Separator();

            if (ImGui::Button("Clear Network"))
            {
                ImGui::OpenPopup("Clear Network?");
            }

            if (ImGui::BeginPopupModal("Clear Network?", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::Text("Remove all nodes and road segments?");

                ImGui::TextDisabled("This operation cannot be undone.");

                ImGui::Separator();

                if (ImGui::Button("Clear", ImVec2(100, 0)))
                {
                    clearNetwork(network);
                    ImGui::CloseCurrentPopup();
                }

                ImGui::SameLine();

                if (ImGui::Button("Cancel", ImVec2(100, 0)))
                {
                    ImGui::CloseCurrentPopup();
                }

                ImGui::EndPopup();
            }
        }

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

            const RoadNode* node = network.getNode(m_selectedNodeId);

            if (node != nullptr)
            {
                m_draggedNodeId = node->id;
                m_dragStartScreenPosition = mouseScreenPosition;
                m_dragOffset = node->position - m_mouseWorldPosition;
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

        switch (m_settings.mode)
        {
            case RoadEditorMode::CreateRoad:
            {
                if (m_settings.showRoadPreview)
                {
                    renderConstructionPreview(ctx, network);
                }

                return;
            }

            case RoadEditorMode::Delete:
            {
                renderDeletionPreview(ctx, network);
                return;
            }

            case RoadEditorMode::Select:
                break;
        }

        if (const RoadNode* hovered = network.getNode(m_hoveredNodeId))
        {
            ctx.drawCircle({     hovered->position.x,     hovered->position.y,     OverlayDepth }, {0.65f}, Resolution, aiko::CYAN);
        }

        if (const RoadNode* selected = network.getNode(m_selectedNodeId))
        {
            ctx.drawCircle({     selected->position.x,     selected->position.y,     OverlayDepth + 0.01f }, {0.8f}, Resolution, aiko::YELLOW);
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

    bool RoadEditor::updateCamera(const aiko::InputContext& input, aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        const aiko::vec2 mousePosition = input.getMouseFramebufferPosition();
        const bool middlePressed = input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE);

        bool cameraChanged = false;

        if (middlePressed)
        {
            if (m_isPanning)
            {
                const aiko::vec2 previousWorld = screenToWorld(m_previousMouseScreenPosition, viewportSize, camera);
                const aiko::vec2 currentWorld = screenToWorld(mousePosition, viewportSize, camera);

                const aiko::vec2 movement = (previousWorld - currentWorld) * m_settings.cameraPanSpeed;

                camera.position.x += movement.x;
                camera.position.y += movement.y;

                cameraChanged = true;
            }

            m_isPanning = true;
        }
        else
        {
            m_isPanning = false;
        }

        m_previousMouseScreenPosition = mousePosition;

        const float scroll = input.getMouseScrollDelta().y;

        if (scroll != 0.0f && std::isfinite(scroll))
        {
            const aiko::vec2 beforeZoom = screenToWorld(mousePosition, viewportSize, camera);
            const float zoomFactor = std::exp(-scroll * m_settings.cameraZoomSpeed);

            camera.position.z = std::clamp(camera.position.z * zoomFactor, m_settings.cameraMinZoom, m_settings.cameraMaxZoom);

            if (m_settings.zoomToCursor)
            {
                const aiko::vec2 afterZoom = screenToWorld(mousePosition, viewportSize, camera);
                const aiko::vec2 correction = beforeZoom - afterZoom;

                camera.position.x += correction.x;
                camera.position.y += correction.y;
            }

            cameraChanged = true;
        }

        camera.target = {
            camera.position.x,
            camera.position.y,
            0.0f
        };

        return cameraChanged || middlePressed;
    }

    void RoadEditor::updateDeletion(const aiko::InputContext& input, RoadNetwork& network)
    {
        if (!input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            return;
        }

        if (m_hoveredNodeId != InvalidNodeId)
        {
            if (network.removeNode(m_hoveredNodeId))
            {
                if (m_selectedNodeId == m_hoveredNodeId)
                {
                    m_selectedNodeId = InvalidNodeId;
                }

                m_hoveredNodeId = InvalidNodeId;
                m_hoveredSegmentId = InvalidSegmentId;
            }

            return;
        }

        if (m_hoveredSegmentId != InvalidSegmentId)
        {
            network.removeSegment(m_hoveredSegmentId);
            m_hoveredSegmentId = InvalidSegmentId;
        }
    }

    SegmentId RoadEditor::findHoveredSegment(const RoadNetwork& network, aiko::vec2 mouseScreenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const
    {
        SegmentId closestSegmentId = InvalidSegmentId;

        float closestDistanceSquared = std::numeric_limits<float>::max();

        const float halfHeight = std::tan( aiko::math::radians(camera.getFOV()) * 0.5f ) * std::abs(camera.position.z);
        const float pixelsPerMeter = static_cast<float>(viewportSize.y) / (2.0f * halfHeight);

        for (const RoadSegment& segment : network.segments())
        {
            const RoadNode* start = network.getNode(segment.startId);

            const RoadNode* end = network.getNode(segment.endId);

            if (start == nullptr || end == nullptr)
            {
                continue;
            }

            const aiko::vec2 startScreen = worldToScreen(start->position, viewportSize, camera);
            const aiko::vec2 endScreen = worldToScreen(end->position, viewportSize, camera);

            const float distanceSquared = distanceToSegmentSquared(mouseScreenPosition, startScreen, endScreen);
            const float pickRadius = segment.profile.totalWidth() * 0.5f * pixelsPerMeter + m_settings.segmentPickTolerancePixels;

            if (distanceSquared <= pickRadius * pickRadius && distanceSquared < closestDistanceSquared)
            {
                closestDistanceSquared = distanceSquared;
                closestSegmentId = segment.id;
            }
        }

        return closestSegmentId;
    }

     void RoadEditor::renderDeletionPreview(aiko::RenderContext& ctx, const RoadNetwork& network) const
    {
        constexpr aiko::Color DeleteColor = {0.9f, 0.15f, 0.15f, 0.45f};
        constexpr aiko::Color OutlineColor = {1.0f, 0.25f, 0.25f, 1.0f};

        constexpr float Depth = 0.025f;

        const auto toPosition = [](aiko::vec2 point, float depth) -> aiko::vec3
        {
            return {point.x, point.y, depth};
        };

        for (const RoadSegment& segment : network.segments())
        {
            const bool highlighted = m_hoveredNodeId != InvalidNodeId ? segment.startId == m_hoveredNodeId || segment.endId == m_hoveredNodeId : segment.id == m_hoveredSegmentId;

            if (!highlighted)
            {
                continue;
            }

            const RoadNode* start = network.getNode(segment.startId);
            const RoadNode* end = network.getNode(segment.endId);

            if (start == nullptr || end == nullptr)
            {
                continue;
            }

            const auto geometry = RoadGeometryBuilder::build(start->position, end->position, segment.profile);

            if (!geometry)
            {
                continue;
            }

            const auto sl = toPosition(geometry->startLeft, Depth);
            const auto sr = toPosition(geometry->startRight, Depth);
            const auto el = toPosition(geometry->endLeft, Depth);
            const auto er = toPosition(geometry->endRight, Depth);

            ctx.drawTriangle(sl, el, sr, DeleteColor);
            ctx.drawTriangle(el, er, sr, DeleteColor);

            ctx.drawLine(sl, el, OutlineColor);
            ctx.drawLine(sr, er, OutlineColor);
            ctx.drawLine(sl, sr, OutlineColor);
            ctx.drawLine(el, er, OutlineColor);
        }

        if (const RoadNode* node = network.getNode(m_hoveredNodeId))
        {
            ctx.drawCircle(toPosition(node->position, 0.05f), {0.8f}, 24, OutlineColor);
        }
    }

    float RoadEditor::distanceToSegmentSquared(aiko::vec2 position, aiko::vec2 start, aiko::vec2 end)
    {
        const aiko::vec2 displacement = end - start;
        const float lengthSquared = aiko::math::dot(displacement, displacement);

        if (lengthSquared <= 0.0f)
        {
            return aiko::math::distanceSquared(position, start);
        }

        const float t = std::clamp(aiko::math::dot( position - start, displacement) / lengthSquared, 0.0f, 1.0f);
        const aiko::vec2 closestPoint = start + displacement * t;
        return aiko::math::distanceSquared(position, closestPoint);
    }

    void RoadEditor::clearNetwork(RoadNetwork& network)
    {
        cancelConstruction();

        m_hoveredNodeId = InvalidNodeId;
        m_selectedNodeId = InvalidNodeId;
        m_draggedNodeId = InvalidNodeId;
        m_hoveredSegmentId = InvalidSegmentId;

        m_isDragging = false;
        m_isPanning = false;

        network.clear();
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
