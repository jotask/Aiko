#pragma once

#include "junction_conflict_matrix.h"
#include "junction_traffic_rules.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <string>
#include <vector>

namespace ts
{
    struct MovementSignalPhase
    {
        float green  = 12.0f;
        float yellow = 3.0f;
        float allRed = 2.0f;
        std::vector<LaneConnectionId> movements;
        bool operator==(const MovementSignalPhase&) const = default;
    };
    struct MovementSignalProgram
    {
        std::vector<MovementSignalPhase> phases;
        bool operator==(const MovementSignalProgram&) const = default;
    };
    struct MovementSignalPosition
    {
        std::size_t phase     = 0;
        JunctionSignal aspect = JunctionSignal::Red;
        float remaining       = 0.0f;
    };
    class MovementSignalModel
    {
    public:
        static constexpr std::size_t MaxPhases = 128, MaxMovements = 512;
        static bool contains(const MovementSignalPhase& phase, const LaneConnectionId& id)
        {
            return std::find(phase.movements.begin(), phase.movements.end(), id) != phase.movements.end();
        }
        static bool validTiming(const MovementSignalPhase& p)
        {
            return std::isfinite(p.green) && p.green >= 5 && p.green <= 120 && std::isfinite(p.yellow) && p.yellow >= 2 && p.yellow <= 10 && std::isfinite(p.allRed) && p.allRed >= 1 && p.allRed <= 10;
        }
        static double duration(const MovementSignalPhase& p)
        {
            return double(p.green) + p.yellow + p.allRed;
        }
        static double cycleLength(const MovementSignalProgram& p)
        {
            double sum = 0;
            for (const auto& phase: p.phases)
                sum += duration(phase);
            return sum;
        }
        static std::string validate(const MovementSignalProgram& p, NodeId node, const LaneNetwork& network, const JunctionConflictMatrix& conflicts)
        {
            if (node == InvalidNodeId || p.phases.empty() || p.phases.size() > MaxPhases)
                return "Program must contain 1-128 phases";
            std::vector<LaneConnectionId> available;
            for (const auto& link: network.connections())
                if (link.nodeId == node)
                    available.push_back(link.id);
            if (available.empty() || available.size() > MaxMovements)
                return "Junction must contain 1-512 movements";
            for (const auto& phase: p.phases)
            {
                if (!validTiming(phase))
                    return "Invalid phase timing";
                if (phase.movements.empty() || phase.movements.size() > MaxMovements)
                    return "Every phase needs at least one movement";
                for (std::size_t i = 0; i < phase.movements.size(); ++i)
                {
                    const auto& id = phase.movements[i];
                    if (std::find(available.begin(), available.end(), id) == available.end() || !conflicts.validMovement(node, id))
                        return "Invalid or removed movement";
                    for (std::size_t j = 0; j < i; ++j)
                        if (id == phase.movements[j] || conflicts.conflicts(node, id, phase.movements[j]))
                            return "A phase contains duplicate or conflicting movements";
                }
            }
            for (const auto& id: available)
                if (std::none_of(p.phases.begin(), p.phases.end(), [&](const auto& phase) { return contains(phase, id); }))
                    return "Every enabled movement must receive green in at least one phase";
            return {};
        }
        // Deterministic greedy conflict coloring; safety is checked again on Apply.
        static MovementSignalProgram automatic(NodeId node, const LaneNetwork& network, const JunctionConflictMatrix& conflicts)
        {
            MovementSignalProgram p;
            for (const auto& link: network.connections())
                if (link.nodeId == node)
                {
                    auto it = std::find_if(p.phases.begin(), p.phases.end(), [&](const auto& phase) { return std::none_of(phase.movements.begin(), phase.movements.end(), [&](const auto& other) { return conflicts.conflicts(node, link.id, other); }); });
                    if (it == p.phases.end())
                    {
                        p.phases.emplace_back();
                        it = p.phases.end() - 1;
                    }
                    it->movements.push_back(link.id);
                }
            return p;
        }
        static MovementSignalPosition position(const MovementSignalProgram& p, double elapsed)
        {
            const double cycle = cycleLength(p);
            if (!std::isfinite(elapsed) || elapsed < 0 || !std::isfinite(cycle) || cycle <= 0)
                return {};
            double t = std::fmod(elapsed, cycle);
            for (std::size_t i = 0; i < p.phases.size(); ++i)
            {
                const auto& phase = p.phases[i];
                if (!validTiming(phase))
                    return {};
                const auto total = duration(phase);
                if (t < phase.green)
                    return {i, JunctionSignal::Green, float(phase.green - t)};
                if (t < double(phase.green) + phase.yellow)
                    return {i, JunctionSignal::Yellow, float(double(phase.green) + phase.yellow - t)};
                if (t < total)
                    return {i, JunctionSignal::Red, float(total - t)};
                t -= total;
            }
            return {};
        }
        static JunctionSignalState signal(const MovementSignalProgram& p, double elapsed, const LaneConnectionId& movement)
        {
            const auto pos = position(p, elapsed);
            if (p.phases.empty() || pos.remaining <= 0)
                return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
            if (contains(p.phases[pos.phase], movement) && pos.aspect == JunctionSignal::Green)
                return {JunctionSignal::Green, pos.remaining, 0};
            double wait         = pos.remaining;
            const auto& current = p.phases[pos.phase];
            if (pos.aspect == JunctionSignal::Green)
                wait += current.yellow + current.allRed;
            else if (pos.aspect == JunctionSignal::Yellow)
                wait += current.allRed;
            bool yellow = pos.aspect == JunctionSignal::Yellow && contains(current, movement);
            for (std::size_t k = 1; k <= p.phases.size(); ++k)
            {
                const auto& phase = p.phases[(pos.phase + k) % p.phases.size()];
                if (contains(phase, movement))
                    return {yellow ? JunctionSignal::Yellow : JunctionSignal::Red, yellow ? pos.remaining : float(wait), float(wait)};
                wait += duration(phase);
            }
            return {JunctionSignal::Red, JunctionTrafficRules::Unknown, JunctionTrafficRules::Unknown};
        }
    };
}
