#include "road_editor.h"

#include "geometry/cubic_bezier.h"
#include "road/road_geometry_builder.h"
#include "road/road_renderer.h"

#include <layers/contexts/input_context.h>
#include <layers/contexts/render_context.h>
#include <models/camera.h>

#include <algorithm>
#include <cmath>
#include <imgui.h>
#include <limits>

namespace ts
{

    void RoadEditor::update(const aiko::InputContext& input, RoadNetwork& network, TrafficManager& traffic, const RoadLayout& layout, aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        m_mouseWorldValid = false;
        m_splitPreview.reset();
        m_hoveredNodeId    = InvalidNodeId;
        m_hoveredSegmentId = InvalidSegmentId;

        const auto resetDrag = [this]()
        {
            m_draggedNodeId = InvalidNodeId;
            m_isDragging    = false;
            m_draggedHandle = CurveHandle::None;
        };

        if (network.getSegment(m_selectedSegmentId) == nullptr)
        {
            m_selectedSegmentId = InvalidSegmentId;
            m_draggedHandle     = CurveHandle::None;
        }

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

        if (!m_mouseWorldValid || cameraInteraction)
        {
            resetDrag();
            m_constructionEnd.reset();
            return;
        }

        // Curve handles take priority over node selection.
        if (m_settings.mode == RoadEditorMode::Select && updateCurveHandles(input, network, camera, viewportSize, mouseScreenPosition))
        {
            return;
        }

        if (m_settings.mode == RoadEditorMode::LaneConnections || m_settings.mode == RoadEditorMode::PlaceSpawner || m_settings.mode == RoadEditorMode::PlaceReceiver || m_settings.mode == RoadEditorMode::SandboxTools)
        {
            return;
        }

        m_hoveredNodeId = findHoveredNode(network, mouseScreenPosition, camera, viewportSize);

        if (m_hoveredNodeId == InvalidNodeId)
        {
            m_hoveredSegmentId = findHoveredSegment(network, layout, mouseScreenPosition, camera, viewportSize);
        }

        // Snap the construction cursor to the original (untrimmed) road curve.
        if (m_settings.mode == RoadEditorMode::CreateRoad && m_hoveredNodeId == InvalidNodeId && m_hoveredSegmentId != InvalidSegmentId)
        {
            const RoadSegment* segment = network.getSegment(m_hoveredSegmentId);
            if (segment != nullptr)
            {
                const RoadNode* start = network.getNode(segment->startId);
                const RoadNode* end   = network.getNode(segment->endId);
                if (start != nullptr && end != nullptr)
                {
                    const auto p0 = start->position;
                    const auto p3 = end->position;
                    const CubicBezier curve{.p0 = p0, .p1 = p0 + segment->curve.startControlOffset, .p2 = p3 + segment->curve.endControlOffset, .p3 = p3};
                    const auto evaluate = [&](float t) { return segment->curve.type == RoadCurveType::CubicBezier ? curve.evaluate(t) : p0 + (p3 - p0) * t; };
                    const auto distance = [&](float t) { return aiko::math::distanceSquared(evaluate(t), m_mouseWorldPosition); };
                    constexpr int Steps = 128;
                    float bestT         = 0.0f;
                    float bestDistance  = distance(bestT);
                    for (int i = 1; i <= Steps; ++i)
                    {
                        const float t = static_cast<float>(i) / Steps;
                        const float d = distance(t);
                        if (d < bestDistance)
                        {
                            bestDistance = d;
                            bestT        = t;
                        }
                    }
                    float lo = std::max(0.0f, bestT - 1.0f / Steps);
                    float hi = std::min(1.0f, bestT + 1.0f / Steps);
                    for (int i = 0; i < 16; ++i)
                    {
                        const float a = lo + (hi - lo) / 3.0f;
                        const float b = hi - (hi - lo) / 3.0f;
                        if (distance(a) < distance(b))
                            hi = b;
                        else
                            lo = a;
                    }
                    const float t       = (lo + hi) * 0.5f;
                    const auto position = evaluate(t);
                    // Avoid creating tiny segments close to existing nodes.
                    constexpr float MinSplitDistance = 1.0f;
                    if (t > 0.001f && t < 0.999f && aiko::math::distanceSquared(position, p0) >= MinSplitDistance * MinSplitDistance && aiko::math::distanceSquared(position, p3) >= MinSplitDistance * MinSplitDistance)
                    {
                        m_splitPreview = position;
                        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT) && !input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_RIGHT))
                        {
                            const auto split = network.splitSegment(m_hoveredSegmentId, t);
                            if (!split)
                                return;
                            traffic.remapSplitSegment(*split);
                            m_hoveredNodeId    = split->nodeId;
                            m_hoveredSegmentId = InvalidSegmentId;
                            m_splitPreview.reset();
                        }
                    }
                    else
                    {
                        // Near a road endpoint, prefer the existing node.
                        m_hoveredNodeId = t < 0.5f ? segment->startId : segment->endId;
                    }
                }
            }
        }

        switch (m_settings.mode)
        {
            case RoadEditorMode::Select:
                updateSelection(input, network, mouseScreenPosition);
                break;

            case RoadEditorMode::CreateRoad:
                updateConstruction(input, network);
                break;

            case RoadEditorMode::Delete:
                updateDeletion(input, network);
                break;

            case RoadEditorMode::PlaceSpawner:
            case RoadEditorMode::PlaceReceiver:
            case RoadEditorMode::SandboxTools:
            case RoadEditorMode::LaneConnections:
                break;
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

        if (ImGui::CollapsingHeader("Automatic Lane Connections", ImGuiTreeNodeFlags_DefaultOpen))
        {
            auto& settings = m_settings.laneConnectionSettings;

            ImGui::Checkbox("Show Connections", &m_settings.showLaneConnections);

            ImGui::SeparatorText("Allowed Movements");

            ImGui::Checkbox("Straight", &settings.allowStraight);
            ImGui::Checkbox("Left Turns", &settings.allowLeftTurns);
            ImGui::Checkbox("Right Turns", &settings.allowRightTurns);
            ImGui::Checkbox("U-Turns", &settings.allowUTurns);

            ImGui::SeparatorText("Geometry");

            ImGui::SliderFloat("Connection Handle Scale", &settings.handleScale, 0.25f, 2.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Connection Sample Spacing", &settings.sampleSpacing, 0.1f, 1.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::Checkbox("Validate Junction Containment", &settings.validateJunctionContainment);

            ImGui::SeparatorText("Turn Classification");

            ImGui::SliderFloat("Straight Angle Threshold", &settings.straightAngleThreshold, 5.0f, 60.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("U-Turn Angle Threshold", &settings.uTurnAngleThreshold, 120.0f, 180.0f, "%.1f deg", ImGuiSliderFlags_AlwaysClamp);
        }

        if (ImGui::CollapsingHeader("Selected Road", ImGuiTreeNodeFlags_DefaultOpen))
        {
            const RoadSegment* segment = network.getSegment(m_selectedSegmentId);

            if (segment == nullptr)
            {
                ImGui::TextDisabled("No road selected");
            }
            else
            {
                ImGui::Text("Segment: %u", segment->id);

                const RoadNode* start = network.getNode(segment->startId);
                const RoadNode* end   = network.getNode(segment->endId);

                if (start != nullptr && end != nullptr)
                {
                    RoadCurve curve = segment->curve;

                    bool changed = false;

                    if (ImGui::RadioButton("Straight##Selected", curve.type == RoadCurveType::Straight))
                    {
                        curve   = {};
                        changed = true;
                    }

                    if (ImGui::RadioButton("Bezier##Selected", curve.type == RoadCurveType::CubicBezier) && curve.type != RoadCurveType::CubicBezier)
                    {
                        const auto displacement = end->position - start->position;

                        curve = {.type = RoadCurveType::CubicBezier, .startControlOffset = displacement / 3.0f, .endControlOffset = displacement / -3.0f};

                        changed = true;
                    }

                    if (curve.type == RoadCurveType::CubicBezier)
                    {
                        float startOffset[2] = {curve.startControlOffset.x, curve.startControlOffset.y};

                        float endOffset[2] = {curve.endControlOffset.x, curve.endControlOffset.y};

                        if (ImGui::DragFloat2("Start Handle", startOffset, 0.1f))
                        {
                            curve.startControlOffset = {startOffset[0], startOffset[1]};

                            changed = true;
                        }

                        if (ImGui::DragFloat2("End Handle", endOffset, 0.1f))
                        {
                            curve.endControlOffset = {endOffset[0], endOffset[1]};

                            changed = true;
                        }
                    }

                    ImGui::SeparatorText("Road Profile");

                    RoadProfile profile = segment->profile;

                    int forward = static_cast<int>(profile.forwardLaneCount);

                    int backward = static_cast<int>(profile.backwardLaneCount);

                    bool profileChanged = false;

                    profileChanged |= ImGui::SliderInt("Forward Lanes##Selected", &forward, 0, 6, "%d", ImGuiSliderFlags_AlwaysClamp);

                    profileChanged |= ImGui::SliderInt("Backward Lanes##Selected", &backward, 0, 6, "%d", ImGuiSliderFlags_AlwaysClamp);

                    profileChanged |= ImGui::SliderFloat("Lane Width##Selected", &profile.laneWidth, 2.0f, 5.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);

                    profileChanged |= ImGui::SliderFloat("Shoulder Width##Selected", &profile.shoulderWidth, 0.0f, 3.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
                    profileChanged |= ImGui::SliderFloat("Speed Limit##Selected", &profile.speedLimitKmh, 5.0f, 130.0f, "%.0f km/h", ImGuiSliderFlags_AlwaysClamp);

                    profile.forwardLaneCount = static_cast<uint32_t>(forward);

                    profile.backwardLaneCount = static_cast<uint32_t>(backward);

                    if (profileChanged)
                    {
                        if (!network.setProfile(segment->id, profile))
                        {
                            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Invalid road profile");
                        }
                    }

                    if (changed)
                    {
                        if (!network.setCurve(segment->id, curve))
                        {
                            ImGui::TextColored(ImVec4(1.0f, 0.3f, 0.3f, 1.0f), "Invalid road curvature");
                        }
                    }

                    const auto geometry = RoadGeometryBuilder::build(start->position, end->position, segment->profile, segment->curve);

                    if (geometry)
                    {
                        ImGui::Text("Road Length: %.2f m", geometry->length);
                        ImGui::Text("Road Width: %.2f m", geometry->width);
                        ImGui::Text("Samples: %zu", geometry->samples.size());
                    }
                }
            }
        }

        if (ImGui::CollapsingHeader("Road Shape", ImGuiTreeNodeFlags_DefaultOpen))
        {
            if (ImGui::RadioButton("Straight Road", m_settings.constructionCurveType == RoadCurveType::Straight))
            {
                m_settings.constructionCurveType = RoadCurveType::Straight;
            }

            if (ImGui::RadioButton("Curved Road", m_settings.constructionCurveType == RoadCurveType::CubicBezier))
            {
                m_settings.constructionCurveType = RoadCurveType::CubicBezier;
            }

            if (m_settings.constructionCurveType == RoadCurveType::CubicBezier)
            {
                ImGui::SliderFloat("Curve Bend", &m_settings.curveBend, -50.0f, 50.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            }

            ImGui::Separator();

            if (ImGui::SliderFloat("Junction Corner Radius", &m_settings.junctionCornerRadius, 0.0f, 20.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp))
            {
                if (!network.setJunctionCornerRadius(m_settings.junctionCornerRadius))
                    m_settings.junctionCornerRadius = network.junctionCornerRadius();
            }
            ImGui::Checkbox("Show Curve Handles", &m_settings.showCurveHandles);
            ImGui::SliderFloat("Handle Pick Radius", &m_settings.controlHandlePickRadiusPixels, 4.0f, 30.0f, "%.1f px", ImGuiSliderFlags_AlwaysClamp);
        }

        if (ImGui::CollapsingHeader("Network", ImGuiTreeNodeFlags_DefaultOpen))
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
            if (ImGui::RadioButton("Lane Connections##EditorMode", m_settings.mode == RoadEditorMode::LaneConnections))
            {
                m_settings.mode = RoadEditorMode::LaneConnections;
            }
            if (ImGui::RadioButton("Place Spawner", m_settings.mode == RoadEditorMode::PlaceSpawner))
            {
                m_settings.mode = RoadEditorMode::PlaceSpawner;
            }
            if (ImGui::RadioButton("Place Receiver", m_settings.mode == RoadEditorMode::PlaceReceiver))
            {
                m_settings.mode = RoadEditorMode::PlaceReceiver;
            }
            if (ImGui::RadioButton("Sandbox tools", m_settings.mode == RoadEditorMode::SandboxTools))
                m_settings.mode = RoadEditorMode::SandboxTools;
        }

        if (ImGui::CollapsingHeader("Road Profile", ImGuiTreeNodeFlags_DefaultOpen))
        {
            RoadProfile profile = m_settings.roadProfile;

            int forward  = static_cast<int>(profile.forwardLaneCount);
            int backward = static_cast<int>(profile.backwardLaneCount);

            ImGui::SliderInt("Forward Lanes", &forward, 0, 6);
            ImGui::SliderInt("Backward Lanes", &backward, 0, 6);

            profile.forwardLaneCount  = static_cast<uint32_t>(forward);
            profile.backwardLaneCount = static_cast<uint32_t>(backward);

            ImGui::SliderFloat("Lane Width", &profile.laneWidth, 2.0f, 5.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Shoulder Width", &profile.shoulderWidth, 0.0f, 3.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Speed Limit", &profile.speedLimitKmh, 5.0f, 130.0f, "%.0f km/h", ImGuiSliderFlags_AlwaysClamp);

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
            ImGui::Checkbox("Show Lane Network", &m_settings.showLaneNetwork);

            if (m_settings.showGrid)
            {

                ImGui::SliderFloat("Grid Size", &m_settings.gridSize, 0.25f, 10.0f, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Grid Extent", &m_settings.gridExtent, 10.0f, 100.0f, "%.1f m", ImGuiSliderFlags_AlwaysClamp);

                int interval = static_cast<int>(m_settings.majorGridInterval);
                if (ImGui::SliderInt("Major Grid Interval", &interval, 2, 10), ImGuiSliderFlags_AlwaysClamp)
                {
                    m_settings.majorGridInterval = static_cast<uint32_t>(interval);
                }

                ImGui::Checkbox("Show Grid Axes", &m_settings.showGridAxes);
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
        const float halfWidth  = halfHeight * aspectRatio;

        const float normalizedX = (screenPosition.x / viewportSize.x) * 2.0f - 1.0f;
        const float normalizedY = 1.0f - (screenPosition.y / viewportSize.y) * 2.0f;

        return {camera.position.x + normalizedX * halfWidth, camera.position.y + normalizedY * halfHeight};
    }

    aiko::vec2 RoadEditor::worldToScreen(aiko::vec2 worldPosition, aiko::ivec2 viewportSize, const aiko::Camera& camera)
    {
        const float aspectRatio = static_cast<float>(viewportSize.x) / static_cast<float>(viewportSize.y);

        const float halfHeight = std::tan(aiko::math::radians(camera.getFOV()) * 0.5f) * std::abs(camera.position.z);
        const float halfWidth  = halfHeight * aspectRatio;

        const float normalizedX = (worldPosition.x - camera.position.x) / halfWidth;
        const float normalizedY = (worldPosition.y - camera.position.y) / halfHeight;

        return {(normalizedX + 1.0f) * 0.5f * viewportSize.x, (1.0f - normalizedY) * 0.5f * viewportSize.y};
    }

    void RoadEditor::updateSelection(const aiko::InputContext& input, RoadNetwork& network, aiko::vec2 mouseScreenPosition)
    {
        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            m_selectedSegmentId = m_hoveredNodeId == InvalidNodeId ? m_hoveredSegmentId : InvalidSegmentId;
            m_selectedNodeId    = m_hoveredNodeId;
            m_draggedNodeId     = InvalidNodeId;
            m_isDragging        = false;

            const RoadNode* node = network.getNode(m_selectedNodeId);

            if (node != nullptr)
            {
                m_draggedNodeId           = node->id;
                m_dragStartScreenPosition = mouseScreenPosition;
                m_dragOffset              = node->position - m_mouseWorldPosition;
            }
        }

        if (!input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            m_draggedNodeId = InvalidNodeId;
            m_isDragging    = false;
            return;
        }

        if (m_draggedNodeId == InvalidNodeId)
        {
            return;
        }

        if (!m_isDragging)
        {
            const float distanceSquared = aiko::math::distanceSquared(mouseScreenPosition, m_dragStartScreenPosition);
            const float threshold       = m_settings.dragThresholdPixels;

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

    void RoadEditor::render(aiko::RenderContext& ctx, const RoadNetwork& network, const RoadLayout& layout)
    {

        if (m_settings.mode == RoadEditorMode::LaneConnections || m_settings.mode == RoadEditorMode::PlaceSpawner || m_settings.mode == RoadEditorMode::PlaceReceiver || m_settings.mode == RoadEditorMode::SandboxTools)
        {
            return;
        }

        constexpr float OverlayDepth = 0.03f;

        if (m_settings.mode == RoadEditorMode::CreateRoad)
        {
            if (m_settings.showRoadPreview)
            {
                renderConstructionPreview(ctx, network);
            }

            return;
        }

        if (m_settings.mode == RoadEditorMode::Delete)
        {
            renderDeletionPreview(ctx, layout);

            if (const RoadNode* node = network.getNode(m_hoveredNodeId))
            {
                ctx.drawCircle({node->position.x, node->position.y, 0.05f}, {0.8f}, 24, aiko::RED);
            }

            return;
        }

        constexpr aiko::Color SelectedSurface = {0.85f, 0.70f, 0.20f, 0.15f};

        for (const RoadLayoutSegment& segment: layout.segments)
        {
            if (segment.id == m_selectedSegmentId)
            {
                RoadRenderer::renderOverlay(ctx, segment.geometry, SelectedSurface, aiko::YELLOW, 0.025f);

                break;
            }
        }

        renderCurveHandles(ctx, network);

        if (const RoadNode* hovered = network.getNode(m_hoveredNodeId))
        {
            ctx.drawCircle({hovered->position.x, hovered->position.y, OverlayDepth}, {0.65f}, 24, aiko::CYAN);
        }

        if (const RoadNode* selected = network.getNode(m_selectedNodeId))
        {
            ctx.drawCircle({selected->position.x, selected->position.y, OverlayDepth + 0.01f}, {0.8f}, 24, aiko::YELLOW);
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
        const float extent  = m_settings.gridExtent;

        if (!std::isfinite(spacing) || spacing <= 0.0f || !std::isfinite(extent) || extent <= 0.0f || m_settings.majorGridInterval == 0)
        {
            return;
        }

        const int count          = static_cast<int>(std::floor(extent / spacing));
        const float actualExtent = count * spacing;

        for (int i = -count; i <= count; ++i)
        {
            const float position    = i * spacing;
            const bool major        = i % static_cast<int>(m_settings.majorGridInterval) == 0;
            const aiko::Color color = major ? MajorColor : MinorColor;
            const bool axis         = i == 0 && m_settings.showGridAxes;

            // Vertical line (parallel to Y)
            ctx.drawLine({position, -actualExtent, GridDepth}, {position, actualExtent, GridDepth}, axis ? AxisYColor : color);

            // Horizontal line (parallel to X)
            ctx.drawLine({-actualExtent, position, GridDepth}, {actualExtent, position, GridDepth}, axis ? AxisXColor : color);
        }
    }

    NodeId RoadEditor::findHoveredNode(const RoadNetwork& network, aiko::vec2 screenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const
    {
        NodeId closestNodeId = InvalidNodeId;

        float closestDistanceSquared = m_settings.nodePickRadiusPixels * m_settings.nodePickRadiusPixels;

        for (const RoadNode& node: network.nodes())
        {
            const aiko::vec2 nodeScreenPosition = worldToScreen(node.position, viewportSize, camera);

            const float distanceSquared = aiko::math::distanceSquared(nodeScreenPosition, screenPosition);

            if (distanceSquared <= closestDistanceSquared)
            {
                closestDistanceSquared = distanceSquared;
                closestNodeId          = node.id;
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

        return {std::round(position.x / spacing) * spacing, std::round(position.y / spacing) * spacing};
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
            return {.position = node->position, .nodeId = node->id};
        }

        if (m_splitPreview)
        {
            return {.position = *m_splitPreview, .nodeId = InvalidNodeId};
        }

        // Snap to nearby nodes.
        if (m_settings.nodeSnapEnabled)
        {
            const RoadNode* closestNode = nullptr;

            float closestDistanceSquared = m_settings.nodeSnapDistance * m_settings.nodeSnapDistance;

            for (const RoadNode& node: network.nodes())
            {
                const float distanceSquared = aiko::math::distanceSquared(position, node.position);
                if (distanceSquared <= closestDistanceSquared)
                {
                    closestDistanceSquared = distanceSquared;
                    closestNode            = &node;
                }
            }

            if (closestNode != nullptr)
            {
                return {.position = closestNode->position, .nodeId = closestNode->id};
            }
        }

        // Propose a new node.
        return {.position = snapToGrid(position), .nodeId = InvalidNodeId};
    }

    bool RoadEditor::commitConstruction(RoadNetwork& network)
    {
        if (!isConstructionValid(network))
        {
            return false;
        }

        const RoadConstructionPoint start = *m_constructionStart;
        const RoadConstructionPoint end   = *m_constructionEnd;

        NodeId startId = start.nodeId;
        NodeId endId   = end.nodeId;

        const bool createStart = startId == InvalidNodeId;
        const bool createEnd   = endId == InvalidNodeId;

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

        const RoadCurve curve     = makeConstructionCurve(start.position, end.position);
        const SegmentId segmentId = network.addSegment(startId, endId, m_settings.roadProfile, curve);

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
            m_constructionStart = RoadConstructionPoint{.position = end.position, .nodeId = endId};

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
        const RoadConstructionPoint& end   = *m_constructionEnd;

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
            for (const RoadSegment& segment: network.segments())
            {
                const bool sameDirection     = segment.startId == start.nodeId && segment.endId == end.nodeId;
                const bool oppositeDirection = segment.startId == end.nodeId && segment.endId == start.nodeId;

                if (sameDirection || oppositeDirection)
                {
                    return false;
                }
            }
        }

        const RoadCurve curve = makeConstructionCurve(start.position, end.position);
        return RoadGeometryBuilder::build(start.position, end.position, m_settings.roadProfile, curve).has_value();
    }

    bool RoadEditor::updateCamera(const aiko::InputContext& input, aiko::Camera& camera, aiko::ivec2 viewportSize)
    {
        const aiko::vec2 mousePosition = input.getMouseFramebufferPosition();
        const bool middlePressed       = input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_MIDDLE);

        bool cameraChanged = false;

        if (middlePressed)
        {
            if (m_isPanning)
            {
                const aiko::vec2 previousWorld = screenToWorld(m_previousMouseScreenPosition, viewportSize, camera);
                const aiko::vec2 currentWorld  = screenToWorld(mousePosition, viewportSize, camera);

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
            const float zoomFactor      = std::exp(-scroll * m_settings.cameraZoomSpeed);

            camera.position.z = std::clamp(camera.position.z * zoomFactor, m_settings.cameraMinZoom, m_settings.cameraMaxZoom);

            if (m_settings.zoomToCursor)
            {
                const aiko::vec2 afterZoom  = screenToWorld(mousePosition, viewportSize, camera);
                const aiko::vec2 correction = beforeZoom - afterZoom;

                camera.position.x += correction.x;
                camera.position.y += correction.y;
            }

            cameraChanged = true;
        }

        camera.target = {camera.position.x, camera.position.y, 0.0f};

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

                m_hoveredNodeId    = InvalidNodeId;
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

    SegmentId RoadEditor::findHoveredSegment(const RoadNetwork& network, const RoadLayout& layout, aiko::vec2 mouseScreenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const
    {
        SegmentId closestId = InvalidSegmentId;

        float closestDistanceSquared = std::numeric_limits<float>::max();

        const float halfHeight = std::tan(aiko::math::radians(camera.getFOV()) * 0.5f) * std::abs(camera.position.z);

        const float pixelsPerMeter = static_cast<float>(viewportSize.y) / (2.0f * halfHeight);

        for (const RoadLayoutSegment& segment: layout.segments)
        {
            if (network.getSegment(segment.id) == nullptr)
            {
                continue;
            }

            const float radius = segment.geometry.width * 0.5f * pixelsPerMeter + m_settings.segmentPickTolerancePixels;

            const float radiusSquared = radius * radius;

            const auto& samples = segment.geometry.samples;

            for (size_t i = 1; i < samples.size(); ++i)
            {
                const auto a = worldToScreen(samples[i - 1].position, viewportSize, camera);

                const auto b = worldToScreen(samples[i].position, viewportSize, camera);

                const float distanceSquared = distanceToSegmentSquared(mouseScreenPosition, a, b);

                if (distanceSquared <= radiusSquared && distanceSquared < closestDistanceSquared)
                {
                    closestDistanceSquared = distanceSquared;
                    closestId              = segment.id;
                }
            }
        }

        return closestId;
    }

    void RoadEditor::renderDeletionPreview(aiko::RenderContext& ctx, const RoadLayout& layout) const
    {
        constexpr aiko::Color DeleteColor = {0.9f, 0.15f, 0.15f, 0.45f};

        constexpr aiko::Color OutlineColor = {1.0f, 0.25f, 0.25f, 1.0f};

        constexpr float Depth = 0.025f;

        for (const RoadLayoutSegment& segment: layout.segments)
        {
            const bool highlighted = m_hoveredNodeId != InvalidNodeId ? segment.startId == m_hoveredNodeId || segment.endId == m_hoveredNodeId : segment.id == m_hoveredSegmentId;

            if (!highlighted)
            {
                continue;
            }

            RoadRenderer::renderOverlay(ctx, segment.geometry, DeleteColor, OutlineColor, Depth);
        }

        for (const RoadJunctionGeometry& junction: layout.junctions)
        {
            if (junction.nodeId != m_hoveredNodeId)
            {
                continue;
            }

            for (const auto& triangle: junction.triangles)
            {
                ctx.drawTriangle({triangle[0].x, triangle[0].y, Depth}, {triangle[1].x, triangle[1].y, Depth}, {triangle[2].x, triangle[2].y, Depth}, DeleteColor);
            }
        }
    }

    float RoadEditor::distanceToSegmentSquared(aiko::vec2 position, aiko::vec2 start, aiko::vec2 end)
    {
        const aiko::vec2 displacement = end - start;
        const float lengthSquared     = aiko::math::dot(displacement, displacement);

        if (lengthSquared <= 0.0f)
        {
            return aiko::math::distanceSquared(position, start);
        }

        const float t                 = std::clamp(aiko::math::dot(position - start, displacement) / lengthSquared, 0.0f, 1.0f);
        const aiko::vec2 closestPoint = start + displacement * t;
        return aiko::math::distanceSquared(position, closestPoint);
    }

    void RoadEditor::clearNetwork(RoadNetwork& network)
    {
        cancelConstruction();

        m_hoveredNodeId    = InvalidNodeId;
        m_selectedNodeId   = InvalidNodeId;
        m_draggedNodeId    = InvalidNodeId;
        m_hoveredSegmentId = InvalidSegmentId;

        m_selectedSegmentId = InvalidSegmentId;
        m_draggedHandle     = CurveHandle::None;

        m_isDragging = false;
        m_isPanning  = false;

        network.clear();
    }

    RoadCurve RoadEditor::makeConstructionCurve(aiko::vec2 start, aiko::vec2 end) const
    {
        if (m_settings.constructionCurveType == RoadCurveType::Straight)
        {
            return {};
        }

        const aiko::vec2 displacement = end - start;
        const float length            = aiko::math::length(displacement);

        if (!std::isfinite(length) || length < MinSegmentLength)
        {
            return {};
        }

        const aiko::vec2 direction = displacement / length;
        const aiko::vec2 normal    = {-direction.y, direction.x};

        return {.type = RoadCurveType::CubicBezier, .startControlOffset = displacement / 3.0f + normal * m_settings.curveBend, .endControlOffset = displacement / -3.0f + normal * m_settings.curveBend};
    }

    bool RoadEditor::updateCurveHandles(const aiko::InputContext& input, RoadNetwork& network, const aiko::Camera& camera, aiko::ivec2 viewportSize, aiko::vec2 mouseScreenPosition)
    {
        if (!m_settings.showCurveHandles)
        {
            m_draggedHandle = CurveHandle::None;
            return false;
        }

        const RoadSegment* segment = network.getSegment(m_selectedSegmentId);

        if (segment == nullptr || segment->curve.type != RoadCurveType::CubicBezier)
        {
            m_draggedHandle = CurveHandle::None;
            return false;
        }

        const RoadNode* start = network.getNode(segment->startId);

        const RoadNode* end = network.getNode(segment->endId);

        if (start == nullptr || end == nullptr)
        {
            m_draggedHandle = CurveHandle::None;
            return false;
        }

        const aiko::vec2 startHandle = start->position + segment->curve.startControlOffset;

        const aiko::vec2 endHandle = end->position + segment->curve.endControlOffset;

        if (input.isMouseButtonJustPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            const float radius = m_settings.controlHandlePickRadiusPixels;

            const float startDistance = aiko::math::distanceSquared(mouseScreenPosition, worldToScreen(startHandle, viewportSize, camera));

            const float endDistance = aiko::math::distanceSquared(mouseScreenPosition, worldToScreen(endHandle, viewportSize, camera));

            if (startDistance <= radius * radius && startDistance <= endDistance)
            {
                m_draggedHandle = CurveHandle::Start;

                m_handleDragOffset = startHandle - m_mouseWorldPosition;
            }
            else if (endDistance <= radius * radius)
            {
                m_draggedHandle = CurveHandle::End;

                m_handleDragOffset = endHandle - m_mouseWorldPosition;
            }
        }

        if (!input.isMouseButtonPressed(aiko::MouseButton::MOUSE_BUTTON_LEFT))
        {
            m_draggedHandle = CurveHandle::None;
            return false;
        }

        if (m_draggedHandle == CurveHandle::None)
        {
            return false;
        }

        const aiko::vec2 handlePosition = m_mouseWorldPosition + m_handleDragOffset;

        RoadCurve curve = segment->curve;
        if (m_draggedHandle == CurveHandle::Start)
            curve.startControlOffset = handlePosition - start->position;
        else
            curve.endControlOffset = handlePosition - end->position;

        network.setCurve(segment->id, curve);

        m_draggedNodeId = InvalidNodeId;
        m_isDragging    = false;

        return true;
    }

    void RoadEditor::renderCurveHandles(aiko::RenderContext& ctx, const RoadNetwork& network) const
    {
        if (!m_settings.showCurveHandles)
        {
            return;
        }

        const RoadSegment* segment = network.getSegment(m_selectedSegmentId);

        if (segment == nullptr || segment->curve.type != RoadCurveType::CubicBezier)
        {
            return;
        }

        const RoadNode* start = network.getNode(segment->startId);

        const RoadNode* end = network.getNode(segment->endId);

        if (start == nullptr || end == nullptr)
        {
            return;
        }

        constexpr float Depth = 0.06f;

        constexpr aiko::Color HandleColor = {0.30f, 0.75f, 1.0f, 1.0f};

        const auto drawHandle = [&](aiko::vec2 node, aiko::vec2 offset, bool dragged)
        {
            const auto control = node + offset;

            const aiko::Color color = dragged ? aiko::YELLOW : HandleColor;

            ctx.drawLine({node.x, node.y, Depth}, {control.x, control.y, Depth}, color);

            ctx.drawCircle({control.x, control.y, Depth}, {0.65f}, 24, color);
        };

        drawHandle(start->position, segment->curve.startControlOffset, m_draggedHandle == CurveHandle::Start);

        drawHandle(end->position, segment->curve.endControlOffset, m_draggedHandle == CurveHandle::End);
    }

    void RoadEditor::renderConstructionPreview(aiko::RenderContext& ctx, const RoadNetwork& network) const
    {
        constexpr float Depth = 0.025f;

        constexpr aiko::Color ValidSurface = {0.22f, 0.60f, 0.77f, 0.25f};

        constexpr aiko::Color ValidOutline = {0.38f, 0.77f, 0.94f, 1.0f};

        constexpr aiko::Color InvalidSurface = {0.89f, 0.34f, 0.34f, 0.35f};

        constexpr aiko::Color InvalidOutline = {0.89f, 0.34f, 0.34f, 1.0f};

        if (m_constructionStart)
        {
            const auto position = m_constructionStart->position;

            ctx.drawCircle({position.x, position.y, 0.05f}, {0.65f}, 24, aiko::YELLOW);
        }

        if (!m_constructionEnd)
        {
            return;
        }

        const auto end = m_constructionEnd->position;

        if (!m_constructionStart)
        {
            ctx.drawCircle({end.x, end.y, 0.05f}, {0.65f}, 24, ValidOutline);

            return;
        }

        const auto start = m_constructionStart->position;

        const bool valid = isConstructionValid(network);

        const auto surfaceColor = valid ? ValidSurface : InvalidSurface;

        const auto outlineColor = valid ? ValidOutline : InvalidOutline;

        ctx.drawCircle({end.x, end.y, 0.05f}, {0.65f}, 24, outlineColor);

        const RoadCurve curve = makeConstructionCurve(start, end);

        const auto geometry = RoadGeometryBuilder::build(start, end, m_settings.roadProfile, curve);

        if (geometry)
        {
            RoadRenderer::renderOverlay(ctx, *geometry, surfaceColor, outlineColor, Depth);
        }
        else
        {
            ctx.drawLine({start.x, start.y, Depth}, {end.x, end.y, Depth}, InvalidOutline);
        }
    }
}
