#include "road_geometry_builder.h"

#include "road_types.h"
#include "geometry/cubic_bezier.h"

#include <math/math.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ts
{
    namespace
    {
        constexpr float MinDerivativeLength = 0.00001f;
        constexpr float TargetSampleSpacing = 0.5f;

        constexpr int MinCurveSubdivisions = 32;
        constexpr int MaxCurveSubdivisions = 512;

        float cross2(aiko::vec2 a, aiko::vec2 b)
        {
            return a.x * b.y - a.y * b.x;
        }

        bool appendSample(
            RoadGeometry& geometry,
            aiko::vec2 position,
            aiko::vec2 derivative,
            float t)
        {
            const float derivativeLength =
                aiko::math::length(derivative);

            if (!aiko::math::isfinite(position) ||
                !std::isfinite(derivativeLength) ||
                derivativeLength <= MinDerivativeLength)
            {
                return false;
            }

            const aiko::vec2 tangent =
                derivative / derivativeLength;

            const aiko::vec2 normal = {
                -tangent.y,
                 tangent.x
            };

            const aiko::vec2 offset =
                normal * (geometry.width * 0.5f);

            RoadSample sample{
                .position = position,
                .tangent = tangent,
                .normal = normal,
                .left = position + offset,
                .right = position - offset,
                .t = t,
                .distance = 0.0f
            };

            if (!aiko::math::isfinite(sample.left) ||
                !aiko::math::isfinite(sample.right))
            {
                return false;
            }

            if (!geometry.samples.empty())
            {
                const RoadSample& previous =
                    geometry.samples.back();

                const float stepLength =
                    aiko::math::length(
                        position - previous.position);

                if (!std::isfinite(stepLength) ||
                    stepLength <= MinDerivativeLength)
                {
                    return false;
                }

                sample.distance =
                    previous.distance + stepLength;

                // Reject locally inverted road triangles.
                const float windingA = cross2(
                    sample.left - previous.left,
                    previous.right - previous.left);

                const float windingB = cross2(
                    sample.right - sample.left,
                    previous.right - sample.left);

                if (!(windingA < 0.0f) ||
                    !(windingB < 0.0f))
                {
                    return false;
                }
            }

            if (!std::isfinite(sample.distance))
            {
                return false;
            }

            geometry.samples.push_back(sample);

            return true;
        }
    }

    std::optional<RoadGeometry> RoadGeometryBuilder::build(aiko::vec2 start, aiko::vec2 end, const RoadProfile& profile, const RoadCurve& curve)
    {
        if (!aiko::math::isfinite(start) ||
            !aiko::math::isfinite(end) ||
            !profile.isValid())
        {
            return std::nullopt;
        }

        const aiko::vec2 displacement = end - start;

        const float chordLength =
            aiko::math::length(displacement);

        if (!std::isfinite(chordLength) ||
            chordLength < MinSegmentLength)
        {
            return std::nullopt;
        }

        RoadGeometry geometry;
        geometry.width = profile.totalWidth();

        if (curve.type == RoadCurveType::Straight)
        {
            geometry.samples.reserve(2);

            if (!appendSample(
                    geometry, start, displacement, 0.0f) ||
                !appendSample(
                    geometry, end, displacement, 1.0f))
            {
                return std::nullopt;
            }
        }
        else if (curve.type == RoadCurveType::CubicBezier)
        {
            const CubicBezier bezier{
                .p0 = start,
                .p1 = start + curve.startControlOffset,
                .p2 = end + curve.endControlOffset,
                .p3 = end
            };

            const float estimatedLength =
                aiko::math::length(bezier.p1 - bezier.p0) +
                aiko::math::length(bezier.p2 - bezier.p1) +
                aiko::math::length(bezier.p3 - bezier.p2);

            if (!std::isfinite(estimatedLength))
            {
                return std::nullopt;
            }

            const int subdivisions = static_cast<int>(
                std::clamp(
                    std::ceil(
                        estimatedLength / TargetSampleSpacing),
                    static_cast<float>(MinCurveSubdivisions),
                    static_cast<float>(MaxCurveSubdivisions)));

            geometry.samples.reserve(subdivisions + 1);

            for (int i = 0; i <= subdivisions; ++i)
            {
                const float t =
                    static_cast<float>(i) /
                    static_cast<float>(subdivisions);

                const aiko::vec2 derivative =
                    bezier.derivative(t);

                const float speed =
                    aiko::math::length(derivative);

                if (!std::isfinite(speed) ||
                    speed <= MinDerivativeLength)
                {
                    return std::nullopt;
                }

                const aiko::vec2 secondDerivative =
                    bezier.secondDerivative(t);

                // Curvature = |B' x B''| / |B'|^3
                const float curvature =
                    std::abs(cross2(
                        derivative, secondDerivative)) /
                    (speed * speed * speed);

                // Prevent the inner road edge from folding.
                if (!std::isfinite(curvature) ||
                    curvature * geometry.width * 0.5f >= 0.95f)
                {
                    return std::nullopt;
                }

                if (!appendSample(
                        geometry,
                        bezier.evaluate(t),
                        derivative,
                        t))
                {
                    return std::nullopt;
                }
            }
        }
        else
        {
            return std::nullopt;
        }

        geometry.length =
            geometry.samples.back().distance;

        return geometry;
    }

    RoadSample RoadGeometryBuilder::sampleAtDistance(
        const RoadGeometry& geometry,
        float distance)
    {
        if (geometry.samples.empty())
        {
            return {};
        }

        if (!std::isfinite(distance))
        {
            return geometry.samples.front();
        }

        if (distance <= 0.0f)
        {
            return geometry.samples.front();
        }

        if (distance >= geometry.length)
        {
            return geometry.samples.back();
        }

        const auto upper = std::lower_bound(
            geometry.samples.begin(),
            geometry.samples.end(),
            distance,
            [](const RoadSample& sample, float value)
            {
                return sample.distance < value;
            });

        const RoadSample& b = *upper;
        const RoadSample& a = *(upper - 1);

        const float interval =
            b.distance - a.distance;

        const float alpha =
            (distance - a.distance) / interval;

        const aiko::vec2 position =
            a.position + (b.position - a.position) * alpha;

        aiko::vec2 tangent =
            a.tangent + (b.tangent - a.tangent) * alpha;

        const float tangentLength =
            aiko::math::length(tangent);

        if (tangentLength > MinDerivativeLength)
        {
            tangent = tangent / tangentLength;
        }
        else
        {
            tangent = a.tangent;
        }

        const aiko::vec2 normal = {
            -tangent.y,
             tangent.x
        };

        const aiko::vec2 offset =
            normal * (geometry.width * 0.5f);

        return {
            .position = position,
            .tangent = tangent,
            .normal = normal,
            .left = position + offset,
            .right = position - offset,
            .t = a.t + (b.t - a.t) * alpha,
            .distance = distance
        };
    }

    RoadGeometry RoadGeometryBuilder::trim(
        const RoadGeometry& geometry,
        float startTrim,
        float endTrim)
    {
        if (geometry.samples.size() < 2)
        {
            return {};
        }

        const float startDistance =
            std::clamp(
                startTrim, 0.0f, geometry.length);

        const float endDistance =
            std::clamp(
                geometry.length - endTrim,
                startDistance,
                geometry.length);

        if (endDistance - startDistance <= MinDerivativeLength)
        {
            return {};
        }

        RoadGeometry result;

        result.width = geometry.width;
        result.length = endDistance - startDistance;

        const auto append =
            [&](RoadSample sample)
            {
                sample.distance -= startDistance;
                result.samples.push_back(sample);
            };

        append(sampleAtDistance(
            geometry, startDistance));

        for (const RoadSample& sample : geometry.samples)
        {
            if (sample.distance > startDistance &&
                sample.distance < endDistance)
            {
                append(sample);
            }
        }

        append(sampleAtDistance(
            geometry, endDistance));

        return result;
    }
}