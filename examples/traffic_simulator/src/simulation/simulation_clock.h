#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace ts
{
    // One simulation time source for vehicles, demand and future logistics.
    // No dependency on rendering or wall-clock APIs.
    class SimulationClock
    {
    public:
        static constexpr double StepSeconds        = 1.0 / 20.0;
        static constexpr unsigned MaxTicksPerFrame = 20;
        static constexpr double MaxFrameSeconds    = 0.25;

        void requestStep()
        {
            m_stepRequested = true;
        }
        std::uint64_t ticks() const
        {
            return m_ticks;
        }
        double simulatedSeconds() const
        {
            return m_ticks * StepSeconds;
        }
        double droppedSeconds() const
        {
            return m_droppedSeconds;
        }
        unsigned lastFrameTicks() const
        {
            return m_lastFrameTicks;
        }

        template<class Tick>
        void advance(double elapsed, bool paused, float timeScale, Tick&& tick)
        {
            m_lastFrameTicks   = 0;
            const auto runTick = [&]()
            {
                tick(static_cast<float>(StepSeconds));
                ++m_ticks;
                ++m_lastFrameTicks;
            };

            if (paused)
            {
                m_wasPaused = true;
                if (m_stepRequested)
                    runTick();
                m_stepRequested = false;
                return;
            }

            m_stepRequested = false;
            // Discard the frame spanning resume; it includes paused wall time.
            if (m_wasPaused)
            {
                m_wasPaused = false;
                return;
            }
            if (!std::isfinite(elapsed) || elapsed <= 0.0 || !std::isfinite(timeScale) || timeScale <= 0.0f)
                return;

            const double scale    = std::clamp(static_cast<double>(timeScale), 0.25, 4.0);
            const double accepted = std::min(elapsed, MaxFrameSeconds);
            m_droppedSeconds += (elapsed - accepted) * scale;
            m_accumulator += accepted * scale;
            constexpr double Epsilon = 1e-10;
            while (m_accumulator + Epsilon >= StepSeconds && m_lastFrameTicks < MaxTicksPerFrame)
            {
                m_accumulator = std::max(0.0, m_accumulator - StepSeconds);
                runTick();
            }
            // Keep the fractional remainder but never accumulate an unbounded backlog.
            if (m_accumulator + Epsilon >= StepSeconds)
            {
                const double whole = std::floor((m_accumulator + Epsilon) / StepSeconds) * StepSeconds;
                m_droppedSeconds += whole;
                m_accumulator = std::max(0.0, m_accumulator - whole);
            }
        }

    private:
        double m_accumulator      = 0.0;
        double m_droppedSeconds   = 0.0;
        std::uint64_t m_ticks     = 0;
        unsigned m_lastFrameTicks = 0;
        bool m_stepRequested      = false;
        bool m_wasPaused          = false;
    };
}
