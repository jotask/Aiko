#pragma once

#include "road_layout.h"
#include "road_network.h"
#include "road_render_settings.h"

#include <types/color.h>

namespace aiko
{
    class RenderContext;
}

namespace ts
{
    class RoadRenderer
    {
    public:
        static void render(
            aiko::RenderContext& ctx,
            const RoadNetwork& network,
            const RoadLayout& layout,
            const RoadRenderSettings& settings);

        static void renderOverlay(
            aiko::RenderContext& ctx,
            const RoadGeometry& geometry,
            const aiko::Color& surfaceColor,
            const aiko::Color& outlineColor,
            float depth);

    private:
        static void renderSurface(
            aiko::RenderContext& ctx,
            const RoadGeometry& geometry);

        static void renderLaneMarkings(
            aiko::RenderContext& ctx,
            const RoadGeometry& geometry,
            const RoadProfile& profile);

        static void renderDirectionArrows(
            aiko::RenderContext& ctx,
            const RoadGeometry& geometry,
            const RoadProfile& profile);

        static void renderNodes(
            aiko::RenderContext& ctx,
            const RoadNetwork& network);

        static void renderJunctions(
            aiko::RenderContext& ctx,
            const RoadLayout& layout);
    };
}