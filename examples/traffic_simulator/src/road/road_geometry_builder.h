#pragma once

#include "road_curve.h"
#include "road_geometry.h"
#include "road_profile.h"

#include <optional>

namespace ts
{
    class RoadGeometryBuilder
    {
    public:
        static std::optional<RoadGeometry> build(aiko::vec2 start, aiko::vec2 end, const RoadProfile& profile, const RoadCurve& curve = {});
        static bool isGeometryValid(const RoadGeometry& geometry);
        static RoadSample sampleAtDistance(const RoadGeometry& geometry, float distance);
        static RoadGeometry trim(const RoadGeometry& geometry, float startTrim, float endTrim);
    };
}