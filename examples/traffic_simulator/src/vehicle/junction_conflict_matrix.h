#pragma once

#include "lane/lane_network.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace ts
{
    // Conservative swept rectangles along the existing sampled paths. Each
    // movement includes the approach while its nose is committed and the exit
    // while its rear is still inside the junction. Unknown movements conflict.
    class JunctionConflictMatrix
    {
    public:
        void rebuild(const LaneNetwork& network, float maxLength, float maxWidth, float margin)
        {
            m_nodes.clear();
            m_pairs = m_conflicts  = 0;
            const float halfLength = maxLength * 0.5f;
            const float halfWidth  = maxWidth * 0.5f;
            const float extent     = halfLength + margin;
            for (const auto& link: network.connections())
            {
                auto& node       = m_nodes[link.nodeId];
                const auto index = node.movements.size();
                node.indices.emplace(key(link.id), index);
                Movement movement;
                movement.id      = link.id;
                const auto* from = network.getLane(link.id.from);
                const auto* to   = network.getLane(link.id.to);
                movement.valid   = from && to && append(movement, from->samples, std::max(0.0f, from->length - extent), from->length, halfLength, halfWidth, margin) && append(movement, link.samples, 0.0f, link.length, halfLength, halfWidth, margin) && append(movement, to->samples, 0.0f, std::min(extent, to->length), halfLength, halfWidth, margin);
                node.movements.push_back(std::move(movement));
            }
            for (auto& [id, node]: m_nodes)
            {
                (void) id;
                const auto n = node.movements.size();
                node.matrix.assign(n * n, true);
                for (std::size_t i = 0; i < n; ++i)
                    for (std::size_t j = i + 1; j < n; ++j)
                    {
                        const auto& a          = node.movements[i];
                        const auto& b          = node.movements[j];
                        const bool conflict    = !a.valid || !b.valid || a.id.from == b.id.from || a.id.to == b.id.to || overlap(a, b);
                        node.matrix[i * n + j] = node.matrix[j * n + i] = conflict;
                        ++m_pairs;
                        if (conflict)
                            ++m_conflicts;
                    }
                // The runtime only needs movement indices and the matrix.
                for (auto& movement: node.movements)
                    movement.boxes.clear();
            }
        }

        [[nodiscard]] bool conflicts(NodeId node, const LaneConnectionId& a, const LaneConnectionId& b) const
        {
            const auto group = m_nodes.find(node);
            if (group == m_nodes.end())
                return true;
            const auto& g = group->second;
            const auto i  = g.indices.find(key(a));
            const auto j  = g.indices.find(key(b));
            if (i == g.indices.end() || j == g.indices.end())
                return true;
            return g.matrix[i->second * g.movements.size() + j->second];
        }
        [[nodiscard]] bool validMovement(NodeId node, const LaneConnectionId& id) const
        {
            const auto group = m_nodes.find(node);
            if (group == m_nodes.end())
                return false;
            const auto& g = group->second;
            const auto it = g.indices.find(key(id));
            return it != g.indices.end() && g.movements[it->second].valid;
        }
        std::size_t pairCount() const
        {
            return m_pairs;
        }
        std::size_t conflictCount() const
        {
            return m_conflicts;
        }

    private:
        struct Vec
        {
            float x, y;
        };
        static Vec point(const aiko::vec2& p)
        {
            return {p.x, p.y};
        }
        static Vec add(Vec a, Vec b)
        {
            return {a.x + b.x, a.y + b.y};
        }
        static Vec sub(Vec a, Vec b)
        {
            return {a.x - b.x, a.y - b.y};
        }
        static Vec mul(Vec a, float s)
        {
            return {a.x * s, a.y * s};
        }
        static float dot(Vec a, Vec b)
        {
            return a.x * b.x + a.y * b.y;
        }
        static float norm(Vec a)
        {
            return std::hypot(a.x, a.y);
        }
        static bool finite(Vec a)
        {
            return std::isfinite(a.x) && std::isfinite(a.y);
        }
        struct Box
        {
            Vec center, axis, normal;
            float longitudinal, lateral;
        };
        struct Movement
        {
            LaneConnectionId id;
            bool valid = false;
            std::vector<Box> boxes;
        };
        using LaneKey = std::tuple<SegmentId, LaneDirection, std::uint32_t>;
        using Key     = std::tuple<LaneKey, LaneKey>;
        static LaneKey key(const LaneId& id)
        {
            return {id.segmentId, id.direction, id.index};
        }
        static Key key(const LaneConnectionId& id)
        {
            return {key(id.from), key(id.to)};
        }
        struct Group
        {
            std::map<Key, std::size_t> indices;
            std::vector<Movement> movements;
            std::vector<bool> matrix;
        };

        static bool append(Movement& movement, const std::vector<LaneSample>& samples, float begin, float end, float halfLength, float halfWidth, float margin)
        {
            if (samples.size() < 2 || !std::isfinite(begin) || !std::isfinite(end) || !(end > begin) || begin < samples.front().distance - 0.001f || end > samples.back().distance + 0.001f)
                return false;
            const auto initial = movement.boxes.size();
            for (std::size_t i = 1; i < samples.size(); ++i)
            {
                const auto& a = samples[i - 1];
                const auto& b = samples[i];
                if (!std::isfinite(a.distance) || !std::isfinite(b.distance) || b.distance <= a.distance)
                    return false;
                const float lo = std::max(begin, a.distance);
                const float hi = std::min(end, b.distance);
                if (hi <= lo)
                    continue;
                const auto p       = point(a.position);
                const auto delta   = sub(point(b.position), p);
                const float length = norm(delta);
                if (!finite(p) || !finite(delta) || !std::isfinite(length) || length <= 0.00001f)
                    return false;
                const auto axis = mul(delta, 1.0f / length);
                const Vec normal{-axis.y, axis.x};
                const float t0 = (lo - a.distance) / (b.distance - a.distance);
                const float t1 = (hi - a.distance) / (b.distance - a.distance);
                // Vehicle heading is interpolated between sample tangents.
                // If both are in the forward half-plane, the maximum sine of
                // their angles bounds lateral overhang throughout this segment.
                auto ta        = point(a.tangent);
                auto tb        = point(b.tangent);
                const float na = norm(ta), nb = norm(tb);
                float lateral = std::hypot(halfLength, halfWidth);
                if (finite(ta) && finite(tb) && na > 0.00001f && nb > 0.00001f)
                {
                    ta = mul(ta, 1.0f / na);
                    tb = mul(tb, 1.0f / nb);
                    if (dot(ta, axis) > 0.0f && dot(tb, axis) > 0.0f)
                        lateral = std::min(lateral, halfWidth + halfLength * std::max(std::abs(dot(ta, normal)), std::abs(dot(tb, normal))));
                }
                movement.boxes.push_back({add(p, mul(delta, (t0 + t1) * 0.5f)), axis, normal, length * (t1 - t0) * 0.5f + std::hypot(halfLength, halfWidth) + margin, lateral + margin});
            }
            return movement.boxes.size() > initial;
        }

        // Separating-axis theorem for two oriented rectangles. Touching is
        // considered conflicting. Conservative envelopes may reject safe pairs.
        static bool overlap(const Box& a, const Box& b)
        {
            const Vec difference = sub(b.center, a.center);
            for (const auto axis: std::array<Vec, 4>{a.axis, a.normal, b.axis, b.normal})
            {
                const float ra = a.longitudinal * std::abs(dot(a.axis, axis)) + a.lateral * std::abs(dot(a.normal, axis));
                const float rb = b.longitudinal * std::abs(dot(b.axis, axis)) + b.lateral * std::abs(dot(b.normal, axis));
                if (std::abs(dot(difference, axis)) > ra + rb + 0.0001f)
                    return false;
            }
            return true;
        }
        static bool overlap(const Movement& a, const Movement& b)
        {
            for (const auto& x: a.boxes)
                for (const auto& y: b.boxes)
                    if (overlap(x, y))
                        return true;
            return false;
        }
        std::map<NodeId, Group> m_nodes;
        std::size_t m_pairs     = 0;
        std::size_t m_conflicts = 0;
    };
}
