#pragma once

#include <assets/types/mesh_asset.h>
#include <types/transient_types.h>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <cstddef>
#include <vector>

namespace aiko
{
    // CPU-side mesh batches. The renderer owns the per-frame GPU upload.
    // Keep opaque line/triangle batches separate; preserve translucent runs.
    class PrimitiveBatch
    {
    public:
        struct Chunk
        {
            TransientTopology topology = TransientTopology::Triangles;
            bool translucent = false;
            MeshAsset mesh;
        };

        void clear()
        {
            for (std::size_t i = 0; i < m_active; ++i)
            {
                auto& mesh = m_chunks[i].mesh;
                mesh.m_vertices.clear();
                mesh.m_indices.clear();
                mesh.m_colors.clear();
                mesh.m_normals.clear();
                mesh.m_tangents.clear();
            }
            m_active = 0;
        }

        std::span<const Chunk> chunks() const { return {m_chunks.data(), m_active}; }

        void line(const vec3& a, const vec3& b, const Color& color)
        {
            append(TransientTopology::Lines, color, {a, b});
        }

        void triangle(const vec3& a, const vec3& b, const vec3& c, const Color& color)
        {
            append(TransientTopology::Triangles, color, {a, b, c});
        }

        void circle(const vec3& center, const vec3& size, uint segments, const Color& color)
        {
            if (segments < 3 || segments > 65535) return;
            constexpr float Tau = 6.2831853071795864769f;
            // Match mesh::factory::generateCircle: diameter 1, clockwise fan.
            const auto point = [&](uint i)
            {
                const float angle = Tau * static_cast<float>(i) / static_cast<float>(segments);
                return vec3{center.x + std::cos(angle) * size.x * 0.5f,
                            center.y + std::sin(angle) * size.y * 0.5f, center.z};
            };
            auto previous = point(0);
            for (uint i = 1; i <= segments; ++i)
            {
                const auto next = i == segments ? point(0) : point(i);
                triangle(center, next, previous, color);
                previous = next;
            }
        }

    private:
        static constexpr std::size_t MaxVertices = 60000;
        std::vector<Chunk> m_chunks;
        std::size_t m_active = 0;

        void append(TransientTopology topology, const Color& color,
                    std::initializer_list<vec3> positions)
        {
            const bool translucent = color.a < 1.0f;
            Chunk* chunk = nullptr;
            // Opaque primitives can be grouped by topology within an opaque run.
            // Alpha primitives only join the immediately preceding matching run.
            for (std::size_t i = m_active; i > 0; --i)
            {
                auto& candidate = m_chunks[i - 1];
                if (candidate.translucent != translucent) break;
                if (candidate.topology == topology && candidate.mesh.m_vertices.size() + positions.size() <= MaxVertices)
                {
                    chunk = &candidate;
                    break;
                }
                if (translucent) break;
            }
            if (!chunk)
            {
                if (m_active == m_chunks.size()) m_chunks.emplace_back();
                chunk = &m_chunks[m_active++];
                chunk->topology = topology;
                chunk->translucent = translucent;
            }
            auto& mesh = chunk->mesh;
            for (const auto& p : positions)
            {
                mesh.m_indices.push_back(static_cast<uint32_t>(mesh.m_vertices.size()));
                mesh.m_vertices.push_back(p);
                mesh.m_colors.push_back(color);
                mesh.m_normals.push_back({0.0f, 0.0f, 1.0f});
                // Unlit primitives do not need computed tangents. Supplying them
                // avoids calculating tangents again during transient staging.
                mesh.m_tangents.push_back({1.0f, 0.0f, 0.0f, 1.0f});
            }
        }
    };
}
