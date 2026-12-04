#pragma once

#include "road_geometry.h"
#include "road_network.h"
#include "road_render_settings.h"
#include "road_types.h"
#include "types/color.h"

namespace aiko
{
    class RenderContext;
}
namespace ts
{
    class RoadRenderer
    {
    public:
        static void render(aiko::RenderContext& ctx, const RoadNetwork& network, const RoadRenderSettings& settings);
    private:
        static void renderSurface(aiko::RenderContext& ctx, const RoadGeometry& geometry);
        static void renderLaneMarkings(aiko::RenderContext& ctx, const RoadGeometry& geometry, const RoadProfile& profile);
        static void renderNodes(aiko::RenderContext& ctx, const RoadNetwork& network);
        static void renderDirectionArrows(aiko::RenderContext& ctx, const RoadGeometry& geometry, const RoadProfile& profile);
    };
}