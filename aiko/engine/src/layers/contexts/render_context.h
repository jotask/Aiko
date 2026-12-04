#pragma once

#include "primitive_batch.h"
#include <aiko_types.h>
#include <math/math.h>
#include <types/color.h>
#include <imgui/aiko_imgui.h>

namespace aiko
{

    class SystemConnector;
    class RenderSystem;
    class Mesh;
    class Model;
    class Material;
    struct Transform;
    struct InstanceData;
    struct GpuVertexDrawDesc;
    class Camera;
    class RenderTarget;
    struct LightData;
    class Font;
    struct GpuInstanceDrawDesc;
    struct GpuBillboardDrawDesc;
    class PostProcessSystem;
    class PostProcessPipeline;

    class RenderContext
    {
    public:
        // Capture existing immediate primitives into a reusable CPU mesh.
        // Other drawing APIs retain their existing behavior.
        template<class Build>
        void capturePrimitives(PrimitiveBatch& batch, Build&& build)
        {
            batch.clear();
            struct Restore
            {
                PrimitiveBatch*& slot;
                PrimitiveBatch* previous;
                ~Restore() { slot = previous; }
            } restore{m_primitiveBatch, m_primitiveBatch};
            m_primitiveBatch = &batch;
            build();
        }
        void drawPrimitiveBatch(const PrimitiveBatch& batch);

        void drawGrid(vec3 pos, vec3 size, ivec2 resolution, Color color);
        void drawPoint(const vec3& pos, const Color& color);
        void drawLine(const vec3& start, const vec3& end, const Color& color);
        void drawRectangle(const vec3& position, const vec3& size);
        void drawCircle(const vec3& pos, const vec3& size, const uint segments, const Color& color);
        void drawTriangle(const vec3& a,const vec3& b,const vec3& c,const Color& color);

        void drawMesh(const Transform& transform, const Mesh& mesh, const Material& material);
        void drawModel(const Transform& transform, const Model& model);
        void drawMeshInstanced(const Mesh& mesh, const Material& material, const InstanceData* instances, u32 instanceCount);
        void drawModelInstanced(const Model& model, const InstanceData* instances, u32 instanceCount);
        void drawVerticesGpu(const GpuVertexDrawDesc& desc);
        void drawMeshInstancedGpu(const GpuInstanceDrawDesc& desc);
        void drawBillboards(const GpuBillboardDrawDesc& desc);
        void drawFullscreen(const Material& material);
        ivec2 getRenderSize() const;
        void renderToTarget(const Camera& camera, RenderTarget& target);
        ImguiTextureId getTextureId(const AssetId& textureId) const;
        ImguiTextureId getTextureId(const AssetId& textureId, const SamplerState& sampler) const;
        void drawText(const Font& font, string_view text, const Transform& transform, float fontSize, Color color = WHITE);

        void submitLight(const LightData& light);

        PostProcessPipeline& postProcessing() const;

    private:
        friend class LayerContext;

        explicit RenderContext(SystemConnector& connector);

        PrimitiveBatch* m_primitiveBatch = nullptr;
        RenderSystem* m_renderSystem = nullptr;
        PostProcessSystem* m_postProcessSystem = nullptr;
    };
}
