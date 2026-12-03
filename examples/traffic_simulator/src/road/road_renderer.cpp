#include "road_renderer.h"

#include "layers/contexts/render_context.h"

namespace ts
{

    void RoadRenderer::render(aiko::RenderContext& ctx, const RoadNetwork& network)
    {
        constexpr float NodeSize = 1.0f;
        constexpr uint NodeResolution = 8;
        constexpr aiko::Color NodeColor = aiko::RED;
        for (const RoadNode& node : network.nodes())
        {
            ctx.drawCircle(node.position, {NodeSize}, NodeResolution, NodeColor);
        }

        constexpr aiko::Color SegmentColor = aiko::MAGENTA;
        for (const RoadSegment& segment : network.segments())
        {
            const RoadNode* start = network.getNode(segment.startId);
            const RoadNode* end = network.getNode(segment.endId);
            if (start == nullptr || end == nullptr)
            {
                continue;
            }
            ctx.drawLine(start->position, end->position, SegmentColor);
        }
    }
}
