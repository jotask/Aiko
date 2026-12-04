#include "road_renderer.h"
#include "road_geometry_builder.h"

#include <layers/contexts/render_context.h>

#include <algorithm>

namespace ts
{
    namespace
    {
        constexpr aiko::Color AsphaltColor =
            {0.235f, 0.251f, 0.275f, 1.0f};

        constexpr aiko::Color RoadEdgesColor =
            {0.878f, 0.878f, 0.878f, 1.0f};

        constexpr aiko::Color LaneSeparatorsColor =
            {0.749f, 0.765f, 0.780f, 1.0f};

        constexpr aiko::Color OpposingTrafficColor =
            {0.910f, 0.776f, 0.357f, 1.0f};

        constexpr aiko::Color DebugNodesColor =
            {0.937f, 0.325f, 0.314f, 1.0f};

        constexpr float SurfaceDepth = 0.0f;
        constexpr float MarkingDepth = 0.01f;
        constexpr float ArrowDepth = 0.015f;
        constexpr float NodeDepth = 0.02f;

        aiko::vec3 toPosition(
            aiko::vec2 position, float depth)
        {
            return {position.x, position.y, depth};
        }

        void drawSurface(
            aiko::RenderContext& ctx,
            const RoadGeometry& geometry,
            const aiko::Color& color,
            float depth)
        {
            for (size_t i = 1;
                 i < geometry.samples.size();
                 ++i)
            {
                const RoadSample& a = geometry.samples[i - 1];
                const RoadSample& b = geometry.samples[i];

                ctx.drawTriangle(
                    toPosition(a.left, depth),
                    toPosition(b.left, depth),
                    toPosition(a.right, depth),
                    color);

                ctx.drawTriangle(
                    toPosition(b.left, depth),
                    toPosition(b.right, depth),
                    toPosition(a.right, depth),
                    color);
            }
        }
    }

    void RoadRenderer::render(
        aiko::RenderContext& ctx,
        const RoadNetwork& network,
        const RoadLayout& layout,
        const RoadRenderSettings& settings)
    {
        renderJunctions(ctx, layout);

        for (const RoadLayoutSegment& segment : layout.segments)
        {
            renderSurface(ctx, segment.geometry);

            if (settings.showLaneMarkings)
            {
                renderLaneMarkings(
                    ctx, segment.geometry, segment.profile);
            }

            if (settings.showDirectionArrows)
            {
                renderDirectionArrows(
                    ctx, segment.geometry, segment.profile);
            }
        }

        if (settings.showNodes)
        {
            renderNodes(ctx, network);
        }
    }

    void RoadRenderer::renderSurface(
        aiko::RenderContext& ctx,
        const RoadGeometry& geometry)
    {
        drawSurface(
            ctx, geometry, AsphaltColor, SurfaceDepth);
    }

    void RoadRenderer::renderLaneMarkings(
        aiko::RenderContext& ctx,
        const RoadGeometry& geometry,
        const RoadProfile& profile)
    {
        const float leftOffset =
            geometry.width * 0.5f -
            profile.shoulderWidth;

        const uint32_t laneCount = profile.laneCount();

        for (uint32_t lane = 0; lane <= laneCount; ++lane)
        {
            const float offset =
                leftOffset -
                static_cast<float>(lane) * profile.laneWidth;

            const bool isEdge =
                lane == 0 || lane == laneCount;

            const bool opposing =
                lane == profile.backwardLaneCount &&
                profile.forwardLaneCount > 0 &&
                profile.backwardLaneCount > 0;

            const aiko::Color color = isEdge
                ? RoadEdgesColor
                : opposing
                    ? OpposingTrafficColor
                    : LaneSeparatorsColor;

            for (size_t i = 1;
                 i < geometry.samples.size();
                 ++i)
            {
                const RoadSample& a = geometry.samples[i - 1];
                const RoadSample& b = geometry.samples[i];

                const auto start =
                    a.position + a.normal * offset;

                const auto end =
                    b.position + b.normal * offset;

                ctx.drawLine(
                    toPosition(start, MarkingDepth),
                    toPosition(end, MarkingDepth),
                    color);
            }
        }
    }

    void RoadRenderer::renderDirectionArrows(
        aiko::RenderContext& ctx,
        const RoadGeometry& geometry,
        const RoadProfile& profile)
    {
        if (geometry.samples.size() < 2)
        {
            return;
        }

        const RoadSample sample =
            RoadGeometryBuilder::sampleAtDistance(
                geometry, geometry.length * 0.5f);

        const float leftOffset =
            geometry.width * 0.5f -
            profile.shoulderWidth;

        const float arrowLength =
            std::min(2.0f, geometry.length * 0.6f);

        const float headLength =
            arrowLength * 0.25f;

        const float headWidth =
            std::min(0.4f, profile.laneWidth * 0.25f);

        for (uint32_t lane = 0;
             lane < profile.laneCount();
             ++lane)
        {
            const float offset =
                leftOffset -
                (static_cast<float>(lane) + 0.5f) *
                profile.laneWidth;

            const auto center =
                sample.position + sample.normal * offset;

            const bool backward =
                lane < profile.backwardLaneCount;

            const aiko::vec2 direction =
                sample.tangent * (backward ? -1.0f : 1.0f);

            const aiko::vec2 normal = {
                -direction.y,
                 direction.x
            };

            const auto tip =
                center + direction * (arrowLength * 0.5f);

            const auto tail =
                center - direction * (arrowLength * 0.5f);

            const auto headBase =
                tip - direction * headLength;

            const auto headLeft =
                headBase + normal * headWidth;

            const auto headRight =
                headBase - normal * headWidth;

            ctx.drawLine(
                toPosition(tail, ArrowDepth),
                toPosition(tip, ArrowDepth),
                RoadEdgesColor);

            ctx.drawLine(
                toPosition(tip, ArrowDepth),
                toPosition(headLeft, ArrowDepth),
                RoadEdgesColor);

            ctx.drawLine(
                toPosition(tip, ArrowDepth),
                toPosition(headRight, ArrowDepth),
                RoadEdgesColor);
        }
    }

    void RoadRenderer::renderNodes(
        aiko::RenderContext& ctx,
        const RoadNetwork& network)
    {
        for (const RoadNode& node : network.nodes())
        {
            ctx.drawCircle(
                toPosition(node.position, NodeDepth),
                {0.4f},
                16,
                DebugNodesColor);
        }
    }

    void RoadRenderer::renderJunctions(
        aiko::RenderContext& ctx,
        const RoadLayout& layout)
    {
        constexpr aiko::Color CornerColor =
            {0.55f, 0.57f, 0.60f, 1.0f};

        for (const RoadJunctionGeometry& junction :
             layout.junctions)
        {
            for (const auto& triangle : junction.triangles)
            {
                ctx.drawTriangle(
                    toPosition(triangle[0], SurfaceDepth),
                    toPosition(triangle[1], SurfaceDepth),
                    toPosition(triangle[2], SurfaceDepth),
                    AsphaltColor);
            }

            for (const auto& corner : junction.corners)
            {
                for (size_t i = 1; i < corner.size(); ++i)
                {
                    ctx.drawLine(
                        toPosition(corner[i - 1], MarkingDepth),
                        toPosition(corner[i], MarkingDepth),
                        CornerColor);
                }
            }
        }
    }

    void RoadRenderer::renderOverlay(
        aiko::RenderContext& ctx,
        const RoadGeometry& geometry,
        const aiko::Color& surfaceColor,
        const aiko::Color& outlineColor,
        float depth)
    {
        if (geometry.samples.size() < 2)
        {
            return;
        }

        const float outlineDepth = depth + 0.001f;

        drawSurface(ctx, geometry, surfaceColor, depth);

        for (size_t i = 1;
             i < geometry.samples.size();
             ++i)
        {
            const RoadSample& a = geometry.samples[i - 1];
            const RoadSample& b = geometry.samples[i];

            ctx.drawLine(
                toPosition(a.left, outlineDepth),
                toPosition(b.left, outlineDepth),
                outlineColor);

            ctx.drawLine(
                toPosition(a.right, outlineDepth),
                toPosition(b.right, outlineDepth),
                outlineColor);
        }

        const RoadSample& start = geometry.samples.front();
        const RoadSample& end = geometry.samples.back();

        ctx.drawLine(
            toPosition(start.left, outlineDepth),
            toPosition(start.right, outlineDepth),
            outlineColor);

        ctx.drawLine(
            toPosition(end.left, outlineDepth),
            toPosition(end.right, outlineDepth),
            outlineColor);
    }
}