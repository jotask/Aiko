#pragma once

#include "vehicle.h"

#include <algorithm>
#include <cmath>

namespace ts
{
    // Brake in advance of a lower speed limit or curvature constraint.
    // Distances are measured along the remaining route, not in world space.
    template<class FreeContinuation>
    inline float targetDrivingSpeed(const Vehicle& v, const LaneNetwork& network, FreeContinuation&& freeContinuation)
    {
        float target         = v.desiredSpeed;
        const float braking  = v.driver.comfortableBraking;
        const float horizon  = std::max(30.0f, v.speed * v.speed / (2.0f * braking) + 10.0f);
        float travelled      = 0.0f;
        auto index           = v.laneIndex;
        auto part            = v.part;
        float local          = v.distance;
        const auto constrain = [&](float limit, float ahead) { target = std::min(target, std::sqrt(limit * limit + 2.0f * braking * std::max(0.0f, ahead))); };
        const auto scan      = [&](const auto& samples, float length, float limit)
        {
            constrain(limit, travelled);
            auto it = std::upper_bound(samples.begin(), samples.end(), local, [](float d, const LaneSample& s) { return d < s.distance; });
            if (it == samples.begin())
                ++it;
            for (; it != samples.end(); ++it)
            {
                const auto& a     = *(it - 1);
                const auto& b     = *it;
                const float ahead = travelled + std::max(0.0f, a.distance - local);
                if (ahead > horizon || a.distance > length)
                    break;
                const float ds = b.distance - a.distance;
                if (ds <= 0.0001f)
                    continue;
                const float cross     = a.tangent.x * b.tangent.y - a.tangent.y * b.tangent.x;
                const float dot       = a.tangent.x * b.tangent.x + a.tangent.y * b.tangent.y;
                const float curvature = std::abs(std::atan2(cross, dot)) / ds;
                if (curvature > 0.0001f)
                    constrain(std::sqrt(v.lateralAcceleration / curvature), ahead);
            }
            travelled += std::max(0.0f, length - local);
            local = 0.0f;
        };
        const auto& route = v.trip.route;
        while (index < route.lanes.size() && travelled <= horizon)
        {
            if (part == VehiclePathPart::Lane)
            {
                const auto* lane = network.getLane(route.lanes[index]);
                if (!lane || lane->samples.size() < 2)
                    break;
                const bool final = index + 1 == route.lanes.size();
                scan(lane->samples, final ? v.trip.endDistance : lane->length, lane->speedLimit);
                if (final)
                    break;
                part = VehiclePathPart::Connection;
            }
            else
            {
                if (index >= route.connections.size())
                    break;
                const auto* link = network.getConnection(route.connections[index]);
                if (!link || link->samples.size() < 2)
                    break;
                const auto* from = network.getLane(link->id.from);
                const auto* to   = network.getLane(link->id.to);
                if (!from || !to)
                    break;
                const float turnLimit = freeContinuation(link->nodeId) ? std::min(from->speedLimit,to->speedLimit) :
                    link->turnType == LaneTurnType::Straight ? 50.0f / 3.6f : 20.0f / 3.6f;
                scan(link->samples, link->length, std::min({from->speedLimit, to->speedLimit, turnLimit}));
                ++index;
                part = VehiclePathPart::Lane;
            }
        }
        return std::max(0.1f, target);
    }

    inline float targetDrivingSpeed(const Vehicle& v, const LaneNetwork& network)
    {
        return targetDrivingSpeed(v,network,[](NodeId){return false;});
    }
}
