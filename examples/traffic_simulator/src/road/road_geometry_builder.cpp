#include "road_geometry_builder.h"

namespace ts
{
    std::optional<RoadGeometry> RoadGeometryBuilder::build(aiko::vec2 start, aiko::vec2 end, const RoadProfile& profile)
    {

        if (aiko::math::isfinite(start) == false || aiko::math::isfinite(end) == false)
        {
            return std::nullopt;
        }

        if (profile.isValid() == false)
        {
            return std::nullopt;
        }

        const aiko::vec2 displacement = end - start;
        const float length = aiko::math::length(displacement);

        if (aiko::math::isfinite(length) == false || length < MinSegmentLength)
        {
            return std::nullopt;
        }

        const aiko::vec2 direction = displacement / length;

        const aiko::vec2 normal = { -direction.y, direction.x };

        const float totalWidth = profile.totalWidth();
        const float halfWidth = totalWidth / 2.0f;
        const aiko::vec2 offset = normal * halfWidth;

        const aiko::vec2 startLeft = start + offset;
        const aiko::vec2 startRight = start - offset;
        const aiko::vec2 endLeft = end + offset ;
        const aiko::vec2 endRight = end - offset;

        if (aiko::math::isfinite(startLeft) == false ||
            aiko::math::isfinite(startRight) == false ||
            aiko::math::isfinite(endLeft) == false ||
            aiko::math::isfinite(endRight) == false)
        {
            return std::nullopt;
        }

        return RoadGeometry{
            .start = start,
            .end = end,
            .direction = direction,
            .normal = normal,
            .length = length,
            .width = totalWidth,
            .startLeft = startLeft,
            .startRight = startRight,
            .endLeft = endLeft,
            .endRight = endRight,
        };
    }
}
