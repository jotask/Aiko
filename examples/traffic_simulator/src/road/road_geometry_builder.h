#pragma once

#include "math/math_vector.h"
#include "road_geometry.h"
#include "road_profile.h"
#include "road_types.h"

#include <optional>

namespace ts
{
    class RoadGeometryBuilder
    {
    public:
        static std::optional<RoadGeometry> build(aiko::vec2 start, aiko::vec2 end, const RoadProfile& profile);
    };
}