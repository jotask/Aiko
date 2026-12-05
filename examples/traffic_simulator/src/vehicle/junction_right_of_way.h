#pragma once

#include "junction_traffic_rules.h"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <span>
#include <tuple>
#include <vector>

namespace ts
{
    enum class ApproachPriority : std::uint8_t
    {
        Yield,
        Normal,
        Priority
    };
    enum class RightOfWayTurn : std::uint8_t
    {
        Straight,
        Right,
        Left,
        UTurn
    };

    struct RightOfWayRequest
    {
        ApproachPriority priority = ApproachPriority::Normal;
        RightOfWayTurn turn       = RightOfWayTurn::Straight;
        // Inbound travel direction in the right-handed road XY plane.
        float headingX             = 0.0f;
        float headingY             = 0.0f;
        float eta                  = std::numeric_limits<float>::infinity();
        std::uint64_t waitingSince = 0;
        std::uint64_t vehicle      = 0;
        float clearAt              = JunctionTrafficRules::Unknown;
        bool stopControlled        = false;
        bool zipperLastServed      = false;
    };

    class RightOfWayModel
    {
    public:
        // Negative: a has precedence. Positive: b has precedence. Zero: tie.
        // Call only for conflicting movements at the same junction.
        [[nodiscard]] static int precedence(const RightOfWayRequest& a, const RightOfWayRequest& b)
        {
            if (a.stopControlled && b.stopControlled)
                return 0;
            if (a.stopControlled != b.stopControlled)
                return a.stopControlled ? 1 : -1;
            if (a.priority != b.priority)
                return a.priority > b.priority ? -1 : 1;
            const float na = std::hypot(a.headingX, a.headingY);
            const float nb = std::hypot(b.headingX, b.headingY);
            if (!std::isfinite(na) || !std::isfinite(nb) || na < 0.0001f || nb < 0.0001f)
                return 0;
            const float ax = a.headingX / na, ay = a.headingY / na;
            const float bx = b.headingX / nb, by = b.headingY / nb;
            const float dot   = ax * bx + ay * by;
            const float cross = ax * by - ay * bx;
            // Opposing traffic: left and U-turns yield to through/right traffic.
            if (dot < -0.85f)
            {
                const bool aCrosses = a.turn == RightOfWayTurn::Left || a.turn == RightOfWayTurn::UTurn;
                const bool bCrosses = b.turn == RightOfWayTurn::Left || b.turn == RightOfWayTurn::UTurn;
                if (aCrosses != bCrosses)
                    return aCrosses ? 1 : -1;
                return 0;
            }
            // Same approach or nearly parallel headings: no right-hand ordering.
            // If b travels north while a travels east, b arrives from a's right.
            if (cross > 0.2f)
                return 1;
            if (cross < -0.2f)
                return -1;
            return 0;
        }

        // Pairwise precedence is NOT a valid std::sort comparator: four-way
        // yielding may form a cycle. Build a directed graph instead.
        template<class Conflicts, class MergeTie = bool (*)(std::size_t, std::size_t)>
        [[nodiscard]] static std::vector<std::size_t> order(std::span<const RightOfWayRequest> requests, Conflicts&& conflicts, bool acceptGaps = false, std::size_t* gapCount = nullptr, MergeTie mergeTie = +[](std::size_t, std::size_t) { return false; })
        {
            const auto n = requests.size();
            std::vector<std::vector<std::size_t>> edges(n);
            std::vector<std::size_t> indegree(n, 0), result;
            std::vector<bool> emitted(n, false);
            result.reserve(n);
            for (std::size_t i = 0; i < n; ++i)
                for (std::size_t j = i + 1; j < n; ++j)
                {
                    if (!conflicts(i, j))
                        continue;
                    int p         = precedence(requests[i], requests[j]);
                    const auto& a = requests[i];
                    const auto& b = requests[j];
                    if (mergeTie(i, j) && a.priority == b.priority && !a.stopControlled && !b.stopControlled)
                        p = a.zipperLastServed == b.zipperLastServed ? 0 : a.zipperLastServed ? 1 : -1;
                    // A lower-precedence approach can go first if it can clear
                    // before the higher-precedence vehicle arrives. Never invert
                    // the order of two STOP approaches using a forecast.
                    if (acceptGaps && !(a.stopControlled && b.stopControlled))
                    {
                        if ((p > 0 && JunctionTrafficRules::fitsGap(a.clearAt, b.eta)) || (p < 0 && JunctionTrafficRules::fitsGap(b.clearAt, a.eta)))
                        {
                            p = -p;
                            if (gapCount)
                                ++*gapCount;
                        }
                    }
                    if (p == 0)
                        continue;
                    const auto from = p < 0 ? i : j;
                    const auto to   = p < 0 ? j : i;
                    edges[from].push_back(to);
                    ++indegree[to];
                }
            const auto better = [&](std::size_t a, std::size_t b)
            {
                const auto& x  = requests[a];
                const auto& y  = requests[b];
                const float xe = std::isfinite(x.eta) && x.eta >= 0.0f ? x.eta : std::numeric_limits<float>::infinity();
                const float ye = std::isfinite(y.eta) && y.eta >= 0.0f ? y.eta : std::numeric_limits<float>::infinity();
                if (!(x.stopControlled && y.stopControlled) && x.priority != y.priority)
                    return x.priority > y.priority;
                return std::tie(x.waitingSince, xe, x.vehicle, a) < std::tie(y.waitingSince, ye, y.vehicle, b);
            };
            while (result.size() < n)
            {
                auto best = n;
                for (std::size_t i = 0; i < n; ++i)
                    if (!emitted[i] && indegree[i] == 0 && (best == n || better(i, best)))
                        best = i;
                // No zero-indegree vertex: resolve a circular yield situation
                // deterministically. This breaks a preference, never a conflict.
                if (best == n)
                    for (std::size_t i = 0; i < n; ++i)
                        if (!emitted[i] && (best == n || better(i, best)))
                            best = i;
                emitted[best] = true;
                result.push_back(best);
                for (const auto next: edges[best])
                    if (!emitted[next] && indegree[next] > 0)
                        --indegree[next];
            }
            return result;
        }
    };
}
