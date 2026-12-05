#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace ts
{
    enum class JunctionSign : std::uint8_t
    {
        None,
        Yield,
        Stop
    };
    enum class JunctionSignal : std::uint8_t
    {
        Red,
        Yellow,
        Green
    };

    struct JunctionSignalPlan
    {
        float greenA = 18.0f;
        float greenB = 18.0f;
        float yellow = 3.0f;
        float allRed = 2.0f;
    };
    struct JunctionSignalState
    {
        JunctionSignal aspect = JunctionSignal::Red;
        float remaining       = 0.0f; // seconds until aspect can change
        float untilGreen      = 0.0f;
    };
    struct JunctionStopProgress
    {
        float stoppedSeconds = 0.0f;
        bool satisfied       = false;
    };

    class JunctionTrafficRules
    {
    public:
        static constexpr float Unknown      = std::numeric_limits<float>::infinity();
        static constexpr float StopDuration = 1.0f;
        static constexpr float StopSpeed    = 0.15f;
        static constexpr float GapMargin    = 1.5f;

        static float cycleLength(const JunctionSignalPlan& p)
        {
            return p.greenA + p.greenB + 2.0f * (p.yellow + p.allRed);
        }
        static bool valid(const JunctionSignalPlan& p)
        {
            return std::isfinite(p.greenA) && p.greenA >= 5.0f && p.greenA <= 120.0f && std::isfinite(p.greenB) && p.greenB >= 5.0f && p.greenB <= 120.0f && std::isfinite(p.yellow) && p.yellow >= 2.0f && p.yellow <= 10.0f && std::isfinite(p.allRed) && p.allRed >= 1.0f && p.allRed <= 10.0f;
        }
        static JunctionSignalState signal(const JunctionSignalPlan& p, double elapsed, int group)
        {
            if (!valid(p) || !std::isfinite(elapsed) || elapsed < 0.0 || (group != 0 && group != 1))
                return {JunctionSignal::Red, Unknown, Unknown};
            const double cycle = cycleLength(p);
            const double start = group == 0 ? 0.0 : double(p.greenA) + p.yellow + p.allRed;
            const double green = group == 0 ? p.greenA : p.greenB;
            double t           = std::fmod(elapsed - start, cycle);
            if (t < 0.0)
                t += cycle;
            if (t < green)
                return {JunctionSignal::Green, float(green - t), 0.0f};
            if (t < green + p.yellow)
                return {JunctionSignal::Yellow, float(green + p.yellow - t), float(cycle - t)};
            return {JunctionSignal::Red, float(cycle - t), float(cycle - t)};
        }
        // A stop is latched for the exact route movement until it changes.
        static JunctionStopProgress updateStop(JunctionStopProgress p, float speed, float stopDistance, float tolerance, float dt)
        {
            if (p.satisfied)
                return p;
            if (!std::isfinite(speed) || speed < 0.0f || !std::isfinite(stopDistance) || stopDistance < 0.0f || !std::isfinite(tolerance) || tolerance < 0.0f || !std::isfinite(dt) || dt <= 0.0f)
                return p;
            if (speed <= StopSpeed && stopDistance <= tolerance)
                p.stoppedSeconds = std::min(StopDuration, p.stoppedSeconds + dt);
            else
                p.stoppedSeconds = 0.0f;
            p.satisfied = p.stoppedSeconds >= StopDuration - 0.00001f;
            return p;
        }
        // A rolling approach may accept a gap; predictions never authorize
        // entry without an actual conflict-free grant.
        static bool fitsGap(float clearAt, float otherArrival, float margin = GapMargin)
        {
            return std::isfinite(clearAt) && clearAt >= 0.0f && std::isfinite(otherArrival) && otherArrival >= 0.0f && std::isfinite(margin) && margin >= 0.0f && double(clearAt) + margin <= otherArrival;
        }
        static bool cannotStopComfortably(float speed, float stopDistance, float braking)
        {
            return std::isfinite(speed) && speed > 0.0f && std::isfinite(stopDistance) && std::isfinite(braking) && braking > 0.0f && double(speed) * speed / (2.0 * braking) + speed * 0.25 > stopDistance;
        }
        static bool mayStartGreen(const JunctionSignalState& state, float eta, float entryBuffer = 0.5f)
        {
            return state.aspect == JunctionSignal::Green && std::isfinite(eta) && eta >= 0.0f && std::isfinite(state.remaining) && std::isfinite(entryBuffer) && entryBuffer >= 0.0f && double(eta) + entryBuffer <= state.remaining;
        }
    };
}
