#include "road_renderer.h"
#include "road_geometry_builder.h"

#include <layers/contexts/render_context.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <math/math.h>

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

        float orient(aiko::vec2 a, aiko::vec2 b, aiko::vec2 c)
        {
            const auto u = b - a;
            const auto v = c - a;
            return u.x * v.y - u.y * v.x;
        }

        // A folded normal-offset cell is not a valid quadrilateral. Treat its
        // four corners as a local swept footprint instead of emitting inverted
        // strip triangles. Adjacent cells share their cross-section edge.
        void drawSweptCell(aiko::RenderContext& ctx, const RoadSample& a,
                           const RoadSample& b, const aiko::Color& color, float depth)
        {
            const auto triangle = [&](aiko::vec2 p, aiko::vec2 q, aiko::vec2 s)
            {
                if (orient(p, q, s) < 0.0f)
                    ctx.drawTriangle(toPosition(p, depth), toPosition(q, depth), toPosition(s, depth), color);
            };
            // Require a convex clockwise quad, not just two clockwise triangles.
            if (orient(a.left, b.left, b.right) < 0.0f &&
                orient(b.left, b.right, a.right) < 0.0f &&
                orient(b.right, a.right, a.left) < 0.0f &&
                orient(a.right, a.left, b.left) < 0.0f)
            {
                triangle(a.left, b.left, a.right);
                triangle(b.left, b.right, a.right);
                return;
            }
            std::array<aiko::vec2, 4> points{a.left, a.right, b.left, b.right};
            std::sort(points.begin(), points.end(), [](const auto& p, const auto& q)
            {
                return p.x < q.x || (p.x == q.x && p.y < q.y);
            });
            std::array<aiko::vec2, 8> hull{};
            std::size_t count = 0;
            for (const auto& p : points)
            {
                while (count >= 2 && orient(hull[count - 2], hull[count - 1], p) <= 0.0f)
                    --count;
                hull[count++] = p;
            }
            const auto lower = count;
            for (int i = 2; i >= 0; --i)
            {
                const auto p = points[static_cast<std::size_t>(i)];
                while (count > lower && orient(hull[count - 2], hull[count - 1], p) <= 0.0f)
                    --count;
                hull[count++] = p;
            }
            if (count > 0) --count; // repeated first vertex
            for (std::size_t i = 1; i + 1 < count; ++i)
                triangle(hull[0], hull[i + 1], hull[i]); // clockwise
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

                drawSweptCell(ctx, a, b, color, depth);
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

                if (aiko::math::dot(end - start, a.tangent) <= 0.0f ||
                    aiko::math::dot(end - start, b.tangent) <= 0.0f)
                    continue;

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

            if (aiko::math::dot(b.left - a.left, a.tangent) > 0.0f &&
                aiko::math::dot(b.left - a.left, b.tangent) > 0.0f)
                ctx.drawLine(toPosition(a.left, outlineDepth),
                             toPosition(b.left, outlineDepth), outlineColor);

            if (aiko::math::dot(b.right - a.right, a.tangent) > 0.0f &&
                aiko::math::dot(b.right - a.right, b.tangent) > 0.0f)
                ctx.drawLine(toPosition(a.right, outlineDepth),
                             toPosition(b.right, outlineDepth), outlineColor);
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