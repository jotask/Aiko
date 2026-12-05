#pragma once
#include "vehicle/vehicle_properties.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ts
{
    // All values are dimensionless multipliers or SI quantities. Never change
    // vehicle dimensions or emergency braking through calibration.
    struct TrafficCalibration
    {
        float acceleration = 1.0f, headway = 1.0f, minimumGap = 1.0f, braking = 1.0f;
        float priorityHorizon = 5.5f, yieldGap = 0.8f;
        bool mandatoryLanes = true, zipperMerges = true, adaptiveSignals = false;
        static bool valid(const TrafficCalibration& p)
        {
            const auto bounded = [](float v, float lo, float hi) { return std::isfinite(v) && v >= lo && v <= hi; };
            return bounded(p.acceleration, .5f, 1.5f) && bounded(p.headway, .75f, 1.75f) && bounded(p.minimumGap, .75f, 1.75f) && bounded(p.braking, .6f, 1.4f) && bounded(p.priorityHorizon, 2.0f, 10.0f) && bounded(p.yieldGap, .5f, 3.0f);
        }
        DriverParameters apply(DriverParameters p) const
        {
            p.acceleration *= acceleration;
            p.timeHeadway *= headway;
            p.minimumGap *= minimumGap;
            p.comfortableBraking = std::min(p.emergencyBraking, p.comfortableBraking * braking);
            return p;
        }
    };
    struct CityFlowPolicy
    {
        static bool strategicLane(float currentRemaining, float candidateRemaining)
        {
            return std::isfinite(currentRemaining) && std::isfinite(candidateRemaining) && candidateRemaining > 0 && currentRemaining - candidateRemaining > std::max(12.0f, .12f * currentRemaining);
        }
        static float adaptiveGreen(float base, float pressure, float largest)
        {
            if (!std::isfinite(base) || !std::isfinite(pressure) || !std::isfinite(largest) || largest <= 0)
                return base;
            return std::clamp(base * (.65f + .70f * std::clamp(pressure / largest, 0.0f, 1.0f)), 5.0f, 120.0f);
        }
        static double travelSeconds(float length, float limit, float speed, float density)
        {
            if (!std::isfinite(length) || length < 0 || !std::isfinite(limit) || limit <= 0)
                return 1e9;
            const float rho      = std::clamp(density, 0.0f, 1.0f);
            const float observed = std::clamp(speed, 1.0f, limit);
            return double(length) / std::max(1.0f, limit * (1 - rho) + observed * rho) + rho * rho * 12.0;
        }
    };
    struct PedestrianCrossing
    {
        float arrivalInterval = 12.0f, walkingSeconds = 8.0f;
        float elapsed = 0, remaining = 0, vehicleWindow = 0;
        float activeWalkingSeconds = 0;
        float progress() const
        {
            return walking && activeWalkingSeconds > 0 ? std::clamp(1.0f - remaining / activeWalkingSeconds, 0.0f, 1.0f) : 0.0f;
        }
        unsigned waiting = 0, walking = 0;
        std::uint64_t completed = 0;
        static bool valid(float interval, float duration)
        {
            return std::isfinite(interval) && interval >= 2 && interval <= 120 && std::isfinite(duration) && duration >= 4 && duration <= 30;
        }
        void request()
        {
            waiting = std::min(100u, waiting + 1);
        }
        bool holdsTraffic() const
        {
            return walking > 0 || (waiting > 0 && vehicleWindow <= 0);
        }
        void tick(float dt, bool occupied)
        {
            if (!valid(arrivalInterval, walkingSeconds) || !std::isfinite(dt) || dt <= 0)
                return;
            vehicleWindow = std::max(0.0f, vehicleWindow - dt);
            elapsed += dt;
            if (elapsed >= arrivalInterval)
            {
                elapsed = std::fmod(elapsed, arrivalInterval);
                request();
            }
            if (walking)
            {
                remaining = std::max(0.0f, remaining - dt);
                if (remaining <= 0)
                {
                    completed += walking;
                    walking       = 0;
                    vehicleWindow = 3.0f;
                }
            }
            // All vehicle movements are held; pedestrians never enter while
            // committed vehicles occupy the junction. Batches avoid starvation.
            if (!walking && waiting && !occupied && vehicleWindow <= 0)
            {
                walking = std::min(10u, waiting);
                waiting -= walking;
                remaining = activeWalkingSeconds = walkingSeconds;
            }
        }
        void restart()
        {
            elapsed = remaining = vehicleWindow = activeWalkingSeconds = 0;
            waiting = walking = 0;
            completed         = 0;
        }
    };
    enum class FacilityKind : std::uint8_t
    {
        RoadExit,
        Residential,
        Commercial,
        Industrial,
        Parking
    };
    struct ParkingVisit
    {
        float remaining              = 0;
        VehicleType type             = VehicleType::Car;
        std::uint64_t pendingJourney = 0;
    };
    struct CityFacility
    {
        FacilityKind kind   = FacilityKind::RoadExit;
        unsigned capacity   = 8;
        float dwellSeconds  = 30;
        bool emitDepartures = false;
        std::vector<ParkingVisit> parked;
        std::uint64_t visits = 0, deliveries = 0, departures = 0, overflow = 0;
        bool configured() const
        {
            return kind != FacilityKind::RoadExit;
        }
        static bool valid(FacilityKind kind, unsigned cap, float dwell)
        {
            return static_cast<unsigned>(kind) <= 4 && cap >= 1 && cap <= 500 && std::isfinite(dwell) && dwell >= 2 && dwell <= 3600;
        }
        bool accepts(VehicleType type) const
        {
            return kind != FacilityKind::Industrial || type != VehicleType::Car;
        }
        bool available(std::size_t inbound) const
        {
            return !configured() || parked.size() + inbound < capacity;
        }
        void arrive(VehicleType type)
        {
            if (!configured())
                return;
            ++visits;
            if (type == VehicleType::LightTruck || type == VehicleType::Van)
                ++deliveries;
            // Never drop a completed trip silently after live capacity edits.
            if (parked.size() >= capacity)
                ++overflow;
            parked.push_back({dwellSeconds, type});
        }
        void tick(float dt)
        {
            for (auto& p: parked)
                p.remaining = std::max(0.0f, p.remaining - dt);
            if (!emitDepartures || !configured())
                departures += std::erase_if(parked, [](const auto& p) { return p.remaining <= 0; });
        }
        void restart()
        {
            parked.clear();
            visits = deliveries = departures = overflow = 0;
        }
    };
}
