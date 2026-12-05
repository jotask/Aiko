#pragma once

#include <intrumentor/profiler.h>
#include <layers/contexts/primitive_batch.h>
#include <layers/contexts/render_context.h>

#include <optional>
#include <utility>

namespace ts
{
    template<class Key>
    class CachedPrimitiveMesh
    {
    public:
        template<class Build>
        void render(aiko::RenderContext& ctx, const Key& key, Build&& build)
        {
            if (!m_key || *m_key != key)
            {
                AIKO_ZONE_NAMED("TrafficCache::rebuildMesh");
                ctx.capturePrimitives(m_batch, std::forward<Build>(build));
                m_key = key;
            }
            ctx.drawPrimitiveBatch(m_batch);
        }

    private:
        std::optional<Key> m_key;
        aiko::PrimitiveBatch m_batch;
    };

    // Dynamic geometry still uses the arena, but one submission per compatible
    // batch rather than one submission per line, triangle or circle.
    class DynamicPrimitiveMesh
    {
    public:
        template<class Build>
        void render(aiko::RenderContext& ctx, Build&& build)
        {
            ctx.capturePrimitives(m_batch, std::forward<Build>(build));
            ctx.drawPrimitiveBatch(m_batch);
        }

    private:
        aiko::PrimitiveBatch m_batch;
    };
}
