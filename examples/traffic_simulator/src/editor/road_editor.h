#pragma once

#include "road/road_layout.h"
#include "road/road_network.h"
#include "road_construction_point.h"
#include "road_editor_settings.h"
#include "traffic/traffic_manager.h"

#include <cstdint>
#include <optional>

namespace aiko
{
    class InputContext;
    class Camera;
    class RenderContext;
}
namespace ts
{

    class RoadEditor
    {
    public:
        void update(const aiko::InputContext& input, RoadNetwork& network, TrafficManager& traffic, const RoadLayout& layout, aiko::Camera& camera, aiko::ivec2 viewportSize);
        void render(aiko::RenderContext& ctx, const RoadNetwork& network, const RoadLayout& layout);
        void renderGrid(aiko::RenderContext& ctx) const;
        void renderSelectionPanel(RoadNetwork& network);
        void renderConstructionPanel(RoadNetwork& network);
        void renderViewPanel();
        void renderNetworkPanel(RoadNetwork& network);
        NodeId selectedNode() const
        {
            return m_selectedNodeId;
        }
        void resetForScenario(const LaneConnectionSettings& c, float radius)
        {
            // Preserve editor preferences, but never retain selection/drag IDs
            // from the previous world.
            const auto preferences = m_settings;
            *this                  = RoadEditor{};
            m_settings             = preferences;
            m_settings.mode        = RoadEditorMode::Select;
            setScenarioSettings(c, radius);
        }
        void setMode(RoadEditorMode mode)
        {
            m_settings.mode = mode;
        }
        void setScenarioSettings(const LaneConnectionSettings& c, float radius)
        {
            m_settings.laneConnectionSettings = c;
            m_settings.junctionCornerRadius   = radius;
        }
        const RoadEditorSettings& settings() const
        {
            return m_settings;
        }

        static aiko::vec2 worldToScreen(aiko::vec2 worldPosition, aiko::ivec2 viewportSize, const aiko::Camera& camera);

    private:
        static aiko::vec2 screenToWorld(aiko::vec2 screenPosition, aiko::ivec2 viewportSize, const aiko::Camera& camera);

        void updateSelection(const aiko::InputContext& input, RoadNetwork& network, aiko::vec2 mouseScreenPosition);
        NodeId findHoveredNode(const RoadNetwork& network, aiko::vec2 screenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const;
        aiko::vec2 snapToGrid(aiko::vec2 position) const;

        void updateConstruction(const aiko::InputContext& input, RoadNetwork& network);
        void renderConstructionPreview(aiko::RenderContext& ctx, const RoadNetwork& network) const;
        RoadConstructionPoint resolveConstructionPoint(const RoadNetwork& network, aiko::vec2 position) const;
        bool commitConstruction(RoadNetwork& network);
        void cancelConstruction();
        bool isConstructionValid(const RoadNetwork& network) const;

        bool updateCamera(const aiko::InputContext& input, aiko::Camera& camera, aiko::ivec2 viewportSize);
        void updateDeletion(const aiko::InputContext& input, RoadNetwork& network);
        SegmentId findHoveredSegment(const RoadNetwork& network, const RoadLayout& layout, aiko::vec2 mouseScreenPosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const;
        void renderDeletionPreview(aiko::RenderContext& ctx, const RoadLayout& layout) const;
        static float distanceToSegmentSquared(aiko::vec2 position, aiko::vec2 start, aiko::vec2 end);
        void clearNetwork(RoadNetwork& network);

        RoadCurve makeConstructionCurve(aiko::vec2 start, aiko::vec2 end) const;
        bool updateCurveHandles(const aiko::InputContext& input, RoadNetwork& network, const aiko::Camera& camera, aiko::ivec2 viewportSize, aiko::vec2 mouseScreenPosition);
        void renderCurveHandles(aiko::RenderContext& ctx, const RoadNetwork& network) const;

        std::optional<aiko::vec2> m_splitPreview;

        RoadEditorSettings m_settings;

        NodeId m_hoveredNodeId  = InvalidNodeId;
        NodeId m_selectedNodeId = InvalidNodeId;
        NodeId m_draggedNodeId  = InvalidNodeId;
        std::optional<RoadConstructionPoint> m_constructionStart;
        std::optional<RoadConstructionPoint> m_constructionEnd;
        aiko::vec2 m_mouseWorldPosition = {0.0f};
        aiko::vec2 m_dragOffset         = {0.0f};
        bool m_isDragging               = false;

        aiko::vec2 m_dragStartScreenPosition = {0.0f};
        bool m_mouseWorldValid               = false;

        SegmentId m_hoveredSegmentId = InvalidSegmentId;

        aiko::vec2 m_previousMouseScreenPosition = {0.0f};
        bool m_isPanning                         = false;

        enum class CurveHandle
        {
            None,
            Start,
            End
        };
        SegmentId m_selectedSegmentId = InvalidSegmentId;
        CurveHandle m_draggedHandle   = CurveHandle::None;
        aiko::vec2 m_handleDragOffset = {0.0f};
    };

}
