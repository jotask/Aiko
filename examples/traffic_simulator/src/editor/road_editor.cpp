#include "road_editor.h"

#include <layers/contexts/render_context.h>

#include <imgui.h>

#include <cmath>
#include <algorithm>

namespace ts
{

    void RoadEditor::update()
    {

    }

    void RoadEditor::render(aiko::RenderContext& ctx)
    {
        if (m_settings.showGrid)
        {
            renderGrid(ctx);
        }
    }

    void RoadEditor::renderImgui()
    {
        if (ImGui::Begin("Road Editor") == false)
        {
            ImGui::End();
            return;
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

        ImGui::End();
    }

    void RoadEditor::renderGrid(aiko::RenderContext& ctx) const
    {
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
}
