#pragma once

#include "road_network.h"
#include "road_types.h"

namespace aiko
{
    class RenderContext;
}
namespace ts
{
    class RoadRenderer
    {
    public:
        static void render(aiko::RenderContext& ctx, const RoadNetwork& network);
    };
}