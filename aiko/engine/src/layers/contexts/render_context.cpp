#include "render_context.h"

#include "systems/render_system.h"
#include "systems/system_connector.h"
#include "systems/post_process_system.h"

namespace aiko
{

    RenderContext::RenderContext(SystemConnector& connector)
    {
        m_renderSystem = connector.find<RenderSystem>();
        AIKO_ASSERT(m_renderSystem != nullptr, "Required system RenderSystem not found");
        m_postProcessSystem = connector.find<PostProcessSystem>();
        AIKO_ASSERT(m_postProcessSystem != nullptr, "PostProcessSystem not found");
    }

    void RenderContext::drawGrid(vec3 pos, vec3 size, ivec2 resolution, Color color)
    {
        m_renderSystem->renderGrid(pos, size, resolution, color);
    }

    void RenderContext::drawPoint(const vec3& pos, const Color& color)
    {
        m_renderSystem->renderPoint(pos, color);
    }

    void RenderContext::drawLine(const vec3& start, const vec3& end, const Color& color)
    {
        if (m_primitiveBatch)
        {
            m_primitiveBatch->line(start, end, color);
            return;
        }
        m_renderSystem->renderLine(start, end, color);
    }

    void RenderContext::drawRectangle(const vec3& position, const vec3& size)
    {
        m_renderSystem->renderRectangle(position, size);
    }

    void RenderContext::drawCircle(const vec3& pos, const vec3& size, const uint segments, const Color& color)
    {
        if (m_primitiveBatch)
        {
            m_primitiveBatch->circle(pos, size, segments, color);
            return;
        }
        m_renderSystem->renderCircle(pos, size, segments, color);
    }

    void RenderContext::drawTriangle(const vec3& a, const vec3& b, const vec3& c, const Color& color)
    {
        if (m_primitiveBatch)
        {
            m_primitiveBatch->triangle(a, b, c, color);
            return;
        }
        m_renderSystem->renderTriangle(a, b, c, color);
    }

    void RenderContext::drawPrimitiveBatch(const PrimitiveBatch& batch)
    {
        m_renderSystem->renderPrimitiveBatch(batch);
    }

    void RenderContext::drawMesh(const Transform& transform, const Mesh& mesh, const Material& material)
    {
        m_renderSystem->render(transform, mesh, material);
    }

    void RenderContext::drawModel(const Transform& transform, const Model& model)
    {
        m_renderSystem->render(transform, model);
    }

    void RenderContext::drawMeshInstanced(const Mesh& mesh, const Material& material, const InstanceData* instances, u32 instanceCount)
    {
        m_renderSystem->renderInstanced(mesh, material, instances, instanceCount);
    }

    void RenderContext::drawModelInstanced(const Model& model, const InstanceData* instances, u32 instanceCount)
    {
        m_renderSystem->renderInstanced(model, instances, instanceCount);
    }

    void RenderContext::drawVerticesGpu(const GpuVertexDrawDesc& desc)
    {
        m_renderSystem->drawVerticesGpu(desc);
    }

    void RenderContext::drawFullscreen(const Material& material)
    {
        m_renderSystem->drawFullscreen(material);
    }

    ivec2 RenderContext::getRenderSize() const
    {
        return m_renderSystem->getRenderSize();
    }

    void RenderContext::drawMeshInstancedGpu(const GpuInstanceDrawDesc& desc)
    {
        m_renderSystem->drawMeshInstancedGpu(desc);
    }

    void RenderContext::drawBillboards(const GpuBillboardDrawDesc& desc)
    {
        m_renderSystem->drawBillboards(desc);
    }

    void RenderContext::renderToTarget(const Camera& camera, RenderTarget& target)
    {
        m_renderSystem->renderToTarget(camera, target);
    }

    ImguiTextureId RenderContext::getTextureId(const AssetId& textureId) const
    {
        return m_renderSystem->getTextureId(textureId);
    }

    ImguiTextureId RenderContext::getTextureId(const AssetId& textureId, const SamplerState& sampler) const
    {
        return m_renderSystem->getTextureId(textureId, sampler);
    }

    void RenderContext::drawText(const Font& font, string_view text, const Transform& transform, float fontSize, Color color)
    {
        m_renderSystem->drawText(font, text, transform, fontSize, color);
    }

    void RenderContext::submitLight(const LightData& light)
    {
        m_renderSystem->submitLight(light);
    }

    PostProcessPipeline& RenderContext::postProcessing() const
    {
        AIKO_ASSERT(m_postProcessSystem != nullptr, "PostProcessSystem not initialized");
        return m_postProcessSystem->pipeline();
    }

}
