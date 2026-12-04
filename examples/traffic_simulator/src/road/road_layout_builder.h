#pragma once

#include "road_layout.h"
#include "road_network.h"

namespace ts
{
    class RoadLayoutBuilder
    {
    public:
        static RoadLayout build(
            const RoadNetwork& network,
            float cornerRadius = 3.0f);
    };
}