#include "road_renderer.h"

#include "layers/contexts/render_context.h"
#include "road_geometry_builder.h"

namespace ts
{

    namespace
    {
        constexpr aiko::Color AsphaltColor = {0.235f, 0.251f, 0.275f, 1.0f};
        constexpr aiko::Color RoadEdgesColor = {0.878f, 0.878f, 0.878f, 1.0f};
        constexpr aiko::Color LaneSeparatorsColor = {0.749f, 0.765f, 0.780f, 1.0f};
        constexpr aiko::Color OpposingTrafficColor = {0.910f, 0.776f, 0.357f, 1.0f};
        constexpr aiko::Color DebugNodesColor = {0.937f, 0.325f, 0.314f, 1.0f};

        constexpr float SurfaceDepth = 0.0f;
        constexpr float MarkingDepth = 0.01f;
        constexpr float NodeDepth = 0.02f;

        constexpr float NodeSize = 0.4f;
        constexpr uint32_t NodeResolution = 16;

        constexpr float ArrowLength = 2.0f;
        constexpr float ArrowHeadLength = 0.5f;
        constexpr float ArrowHeadWidth = 0.4f;
        constexpr float ArrowDepth = 0.015f;
        constexpr aiko::Color ArrowColor = RoadEdgesColor;

        aiko::vec3 toRenderPosition(aiko::vec2 position, float depth) { return {position.x, position.y, depth}; }
    }

    void RoadRenderer::render(aiko::RenderContext& ctx, const RoadNetwork& network, const RoadRenderSettings& settings)
    {
        for (const RoadSegment& segment : network.segments())
        {
            const RoadNode* start = network.getNode(segment.startId);
            const RoadNode* end = network.getNode(segment.endId);

            if (start == nullptr || end == nullptr)
            {
                continue;
            }

            const auto geometry = RoadGeometryBuilder::build(start->position, end->position, segment.profile);
            if (geometry.has_value() == false)
            {
                continue;
            }

            renderSurface(ctx, *geometry);
            if (settings.showLaneMarkings)
            {
                renderLaneMarkings(ctx, *geometry, segment.profile);
            }
            if (settings.showDirectionArrows)
            {
                renderDirectionArrows(ctx, *geometry, segment.profile);
            }
        }

        if (settings.showNodes)
        {
            renderNodes(ctx, network);
        }
    }

    void RoadRenderer::renderSurface(aiko::RenderContext& ctx, const RoadGeometry& geometry)
    {
        const auto startLeft = toRenderPosition(geometry.startLeft, SurfaceDepth);
        const auto startRight = toRenderPosition(geometry.startRight, SurfaceDepth);
        const auto endLeft = toRenderPosition(geometry.endLeft, SurfaceDepth);
        const auto endRight = toRenderPosition(geometry.endRight, SurfaceDepth);

        ctx.drawTriangle(startLeft, endLeft, startRight, AsphaltColor);
        ctx.drawTriangle(endLeft, endRight, startRight, AsphaltColor);
    }

    void RoadRenderer::renderLaneMarkings(aiko::RenderContext& ctx, const RoadGeometry& geometry, const RoadProfile& profile)
    {
        const float halfWidth = geometry.width / 2.0f;
        const float leftLaneOffset = halfWidth - profile.shoulderWidth;

        const uint32_t laneCount = profile.laneCount();

        for (uint32_t i = 0; i <= laneCount; ++i)
        {
            const float lateralOffset = leftLaneOffset - static_cast<float>(i) * profile.laneWidth;

            const aiko::vec2 offset = geometry.normal * lateralOffset;

            const aiko::vec2 start = geometry.start + offset;
            const aiko::vec2 end = geometry.end + offset;

            const bool isEdge = i == 0 || i == laneCount;
            const bool isOpposingTraffic = i == profile.backwardLaneCount && profile.backwardLaneCount > 0 && profile.forwardLaneCount > 0;

            aiko::Color color = LaneSeparatorsColor;

            if (isEdge)
            {
                color = RoadEdgesColor;
            }
            else if (isOpposingTraffic)
            {
                color = OpposingTrafficColor;
            }

            ctx.drawLine(toRenderPosition(start, MarkingDepth), toRenderPosition(end, MarkingDepth), color);
        }
    }

    void RoadRenderer::renderNodes(aiko::RenderContext& ctx, const RoadNetwork& network)
    {
        for (const RoadNode& node : network.nodes())
        {
            ctx.drawCircle(toRenderPosition(node.position, NodeDepth), {NodeSize}, NodeResolution, DebugNodesColor);
        }
    }

    void RoadRenderer::renderDirectionArrows(aiko::RenderContext& ctx, const RoadGeometry& geometry, const RoadProfile& profile)
    {
        const float leftLaneOffset = geometry.width / 2.0f - profile.shoulderWidth;
        const aiko::vec2 midpoint = geometry.start + geometry.direction * (geometry.length / 2.0f);

        for (uint32_t i = 0; i < profile.laneCount(); ++i)
        {
            const float lateralOffset = leftLaneOffset - (static_cast<float>(i) + 0.5f) * profile.laneWidth;
            const aiko::vec2 center = midpoint + geometry.normal * lateralOffset;
            const bool backward = i < profile.backwardLaneCount;
            const aiko::vec2 direction = geometry.direction * (backward ? -1.0f : 1.0f);
            const aiko::vec2 normal = {-direction.y, direction.x};

            const aiko::vec2 tip = center + direction * (ArrowLength / 2.0f);
            const aiko::vec2 tail = center - direction * (ArrowLength / 2.0f);

            const aiko::vec2 headBase = tip - direction * ArrowHeadLength;
            const aiko::vec2 headLeft = headBase + normal * ArrowHeadWidth;
            const aiko::vec2 headRight = headBase - normal * ArrowHeadWidth;

            ctx.drawLine(toRenderPosition(tail, ArrowDepth), toRenderPosition(tip, ArrowDepth), ArrowColor);
            ctx.drawLine(toRenderPosition(tip, ArrowDepth), toRenderPosition(headLeft, ArrowDepth), ArrowColor);
            ctx.drawLine(toRenderPosition(tip, ArrowDepth), toRenderPosition(headRight, ArrowDepth), ArrowColor);
        }
    }

}
