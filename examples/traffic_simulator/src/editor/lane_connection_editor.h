#pragma once

#include "lane/lane_connection_settings.h"
#include "lane/lane_network.h"
#include "road/road_layout.h"
#include "traffic/traffic_manager.h"
#include "types/color.h"

#include <optional>
#include <string>

namespace aiko
{
    class InputContext;
    class RenderContext;
    class Camera;
}

namespace ts
{
    class RoadNetwork;

    class LaneConnectionEditor
    {
    public:
        void update(const aiko::InputContext& input, const RoadNetwork& roads, const RoadLayout& layout, const LaneNetwork& lanes, TrafficManager& traffic, const LaneConnectionSettings& settings, const aiko::Camera& camera, aiko::ivec2 viewportSize);

        void render(aiko::RenderContext& ctx, const RoadNetwork& roads, const RoadLayout& layout, const LaneNetwork& lanes, const TrafficManager& traffic, const LaneConnectionSettings& settings) const;

        void renderPanel(const LaneNetwork& lanes, TrafficManager& traffic);
        NodeId selectedJunction() const
        {
            return m_selectedJunctionId;
        }

        void clearSelection();

    private:
        static const RoadJunctionGeometry* findJunction(const RoadLayout& layout, NodeId nodeId);

        NodeId findHoveredJunction(const RoadNetwork& roads, const RoadLayout& layout, aiko::vec2 mousePosition, const aiko::Camera& camera, aiko::ivec2 viewportSize) const;

        std::optional<LaneId> findHoveredLane(const LaneNetwork& lanes, aiko::vec2 mousePosition, const aiko::Camera& camera, aiko::ivec2 viewportSize, bool incoming) const;

        void toggleConnection(const RoadLayout& layout, const LaneNetwork& lanes, TrafficManager& traffic, const LaneConnectionSettings& settings, const LaneId& target);

        void renderJunctionHighlight(aiko::RenderContext& ctx, const RoadJunctionGeometry& junction) const;

        void renderConnections(aiko::RenderContext& ctx, const LaneNetwork& lanes) const;

        void renderEndpoints(aiko::RenderContext& ctx, const LaneNetwork& lanes, const TrafficManager& traffic) const;

        static void renderLaneHighlight(aiko::RenderContext& ctx, const Lane& lane, const aiko::Color& color, float depth);

        void renderLaneHighlights(aiko::RenderContext& ctx, const LaneNetwork& lanes, const TrafficManager& traffic) const;

        void renderConnectionPreview(aiko::RenderContext& ctx, const RoadJunctionGeometry& junction, const LaneNetwork& lanes, const TrafficManager& traffic, const LaneConnectionSettings& settings) const;

        NodeId m_selectedJunctionId = InvalidNodeId;
        NodeId m_hoveredJunctionId  = InvalidNodeId;

        std::optional<LaneId> m_selectedIncomingLane;
        std::optional<LaneId> m_hoveredIncomingLane;
        std::optional<LaneId> m_hoveredOutgoingLane;

        float m_junctionPickRadiusPixels = 16.0f;
        float m_lanePickRadiusPixels     = 12.0f;

        float m_endpointSize = 0.45f;

        std::string m_statusMessage;
    };
}
