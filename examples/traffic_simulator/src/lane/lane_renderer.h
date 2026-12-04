#pragma once

#include "lane_network.h"

namespace aiko
{
    class RenderContext;
}

namespace ts
{
    class LaneRenderer
    {
    public:
        static void render(aiko::RenderContext& ctx, const LaneNetwork& network);
        static void renderConnections(aiko::RenderContext& ctx, const LaneNetwork& network);
    };
}
