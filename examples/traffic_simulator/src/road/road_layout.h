#pragma once

#include "road_geometry.h"
#include "road_profile.h"
#include "road_types.h"

#include <array>
#include <vector>

namespace ts
{
    struct RoadLayoutSegment
    {
        SegmentId id = InvalidSegmentId;

        NodeId startId = InvalidNodeId;
        NodeId endId   = InvalidNodeId;

        RoadProfile profile;
        RoadGeometry geometry;

        float startTrim = 0.0f;
        float endTrim   = 0.0f;
    };

    struct RoadJunctionGeometry
    {
        NodeId nodeId = InvalidNodeId;

        std::vector<std::array<aiko::vec2, 3>> triangles;
        std::vector<std::vector<aiko::vec2>> corners;
    };

    struct RoadLayout
    {
        bool valid = true;
        std::vector<RoadLayoutSegment> segments;
        std::vector<RoadJunctionGeometry> junctions;
    };
}