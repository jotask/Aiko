#pragma once

#include "lane/lane_network.h"

#include <cmath>
#include <cstddef>
#include <map>
#include <optional>
#include <tuple>
#include <vector>

namespace ts
{
    class LaneGraph
    {
    public:
        struct Edge
        {
            std::size_t target;
            LaneConnectionId connection;
            double cost;
        };

        struct Vertex
        {
            LaneId id;
            double length;
            std::vector<Edge> outgoing;
        };

        void rebuild(const LaneNetwork& network)
        {
            m_vertices.clear();
            m_indices.clear();
            m_edgeCount = 0;

            for (const Lane& lane: network.lanes())
            {
                if (!lane.id.isValid() || lane.samples.size() < 2 || !std::isfinite(lane.length) || lane.length <= 0.0f)
                    continue;
                if (m_indices.emplace(key(lane.id), m_vertices.size()).second)
                    m_vertices.push_back({lane.id, lane.length, {}});
            }

            for (const LaneConnection& connection: network.connections())
            {
                const auto from = indexOf(connection.id.from);
                const auto to   = indexOf(connection.id.to);
                if (!from || !to || connection.samples.size() < 2 || !std::isfinite(connection.length) || connection.length < 0.0f)
                    continue;
                m_vertices[*from].outgoing.push_back({*to, connection.id, connection.length + m_vertices[*to].length});
                ++m_edgeCount;
            }
        }

        [[nodiscard]] std::optional<std::size_t> indexOf(const LaneId& id) const
        {
            const auto it = m_indices.find(key(id));
            if (it == m_indices.end())
                return std::nullopt;
            return it->second;
        }

        [[nodiscard]] const std::vector<Vertex>& vertices() const
        {
            return m_vertices;
        }
        [[nodiscard]] std::size_t edgeCount() const
        {
            return m_edgeCount;
        }

    private:
        using Key = std::tuple<SegmentId, LaneDirection, unsigned int>;
        static Key key(const LaneId& id)
        {
            return {id.segmentId, id.direction, id.index};
        }
        std::map<Key, std::size_t> m_indices;
        std::vector<Vertex> m_vertices;
        std::size_t m_edgeCount = 0;
    };
}
