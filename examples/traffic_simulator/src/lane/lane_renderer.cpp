#include "lane_renderer.h"

#include <layers/contexts/render_context.h>

#include <algorithm>

namespace ts
{
    namespace
    {
        constexpr float LaneDepth = 0.07f;
        constexpr float ArrowDepth = 0.075f;
        constexpr float EndpointDepth = 0.08f;

        constexpr float EndpointSize = 0.25f;
        constexpr uint32_t EndpointResolution = 12;

        constexpr aiko::Color ForwardColor =
            {0.30f, 0.75f, 1.0f, 1.0f};

        constexpr aiko::Color BackwardColor =
            {0.75f, 0.45f, 1.0f, 1.0f};

        constexpr aiko::Color StartColor =
            {0.25f, 0.90f, 0.45f, 1.0f};

        constexpr aiko::Color EndColor =
            {1.0f, 0.55f, 0.15f, 1.0f};

        aiko::vec3 toPosition(
            aiko::vec2 position,
            float depth)
        {
            return {position.x, position.y, depth};
        }

        void renderArrow(
            aiko::RenderContext& ctx,
            const Lane& lane,
            const aiko::Color& color)
        {
            const float distance = lane.length * 0.5f;

            const auto upper = std::lower_bound(
                lane.samples.begin(),
                lane.samples.end(),
                distance,
                [](const LaneSample& sample, float value)
                {
                    return sample.distance < value;
                });

            if (upper == lane.samples.begin() ||
                upper == lane.samples.end())
            {
                return;
            }

            const LaneSample& a = *(upper - 1);
            const LaneSample& b = *upper;

            const float interval =
                b.distance - a.distance;

            if (interval <= 0.0f)
            {
                return;
            }

            const float alpha =
                (distance - a.distance) / interval;

            const aiko::vec2 position =
                a.position +
                (b.position - a.position) * alpha;

            aiko::vec2 tangent =
                a.tangent +
                (b.tangent - a.tangent) * alpha;

            const float length =
                aiko::math::length(tangent);

            if (length <= 0.000001f)
            {
                return;
            }

            tangent = tangent / length;

            const aiko::vec2 normal = {
                -tangent.y,
                 tangent.x
            };

            const float arrowLength =
                std::min(0.75f, lane.length * 0.2f);

            const float arrowWidth =
                std::min(0.35f, lane.width * 0.2f);

            const aiko::vec2 tip =
                position + tangent * arrowLength;

            const aiko::vec2 base =
                position - tangent * arrowLength;

            const aiko::vec2 left =
                base + normal * arrowWidth;

            const aiko::vec2 right =
                base - normal * arrowWidth;

            ctx.drawLine(
                toPosition(left, ArrowDepth),
                toPosition(tip, ArrowDepth),
                color);

            ctx.drawLine(
                toPosition(right, ArrowDepth),
                toPosition(tip, ArrowDepth),
                color);
        }
    }

    void LaneRenderer::render(
        aiko::RenderContext& ctx,
        const LaneNetwork& network)
    {
        for (const Lane& lane : network.lanes())
        {
            if (lane.samples.size() < 2)
            {
                continue;
            }

            const aiko::Color color =
                lane.id.direction == LaneDirection::Forward
                    ? ForwardColor
                    : BackwardColor;

            for (size_t i = 1; i < lane.samples.size(); ++i)
            {
                ctx.drawLine(
                    toPosition(
                        lane.samples[i - 1].position,
                        LaneDepth),

                    toPosition(
                        lane.samples[i].position,
                        LaneDepth),

                    color);
            }

            ctx.drawCircle(
                toPosition(
                    lane.samples.front().position,
                    EndpointDepth),
                {EndpointSize},
                EndpointResolution,
                StartColor);

            ctx.drawCircle(
                toPosition(
                    lane.samples.back().position,
                    EndpointDepth),
                {EndpointSize},
                EndpointResolution,
                EndColor);

            renderArrow(ctx, lane, color);
        }
    }
}