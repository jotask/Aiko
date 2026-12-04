#pragma once

#include <memory>
#include <unordered_map>

#include <aiko_types.h>
#include <aiko_renderer.h>
#include <math/math_bounds.h>

#include "components/compute_shader_component.h"
#include "components/mesh_component.h"
#include "components/model_component.h"
#include "components/sprite_component.h"
#include "systems/base_system.h"
#include "models/game_object.h"
#include "models/model.h"
#include "utils/primitive_mesh_cache.h"

namespace aiko
{

    class SceneSystem;
    class RenderModule;
    class AssetSystem;
    class RenderTarget;
    class Font;
    class PrimitiveBatch;
    struct GpuBillboardDrawDesc;

    class RenderSystem : public BaseSystem
    {
    public:

        friend class Mesh;
        friend class Shader;

        RenderSystem();
        virtual ~RenderSystem() = default;

        virtual void init() override;
        virtual void dispose() override;

        void submitLight(const LightData& light);

        void submitMesh(const Transform& trans, const AssetId&, const Material&);

        void render(const Transform& trans, const Mesh&, const Material&);
        void render(const Transform& trans, const Model& model);

        void render(const Transform& trans, const MeshComponent& meshComponent);
        void render(const Transform& trans, const ModelComponent& modelComponent);
        void render(const Transform& trans, const SpriteComponent& meshComponent);

        void renderInstanced( const Mesh& mesh, const Material& material, const InstanceData* instances, u32 instanceCount);
        void renderInstanced(const Model& model, const InstanceData* instances, u32 instanceCount);

        void drawVerticesGpu(const GpuVertexDrawDesc& desc);
        void drawMeshInstancedGpu(const GpuInstanceDrawDesc& desc);
        void drawBillboards(const GpuBillboardDrawDesc& desc);

        void drawFullscreen(const Material& material);
        ivec2 getRenderSize() const;

        void dispatch(const ComputePass& pass, const AssetId& shaderId);
        void dispatch(const ComputePass& pass, const ComputeShaderComponent& component);

        ReadbackId requestReadback(const ComputeReadbackRequest& request);
        bool pollReadback(ReadbackId id, ComputeReadbackResult& result);
        void cancelReadback(ReadbackId id);

        void renderToTarget(const Camera& camera, RenderTarget& target);
        const FrameBuffer& getTargetTexture() const;

        Camera* getMainCamera();

        void clearCaches();

        ImguiTextureId getTargetTextureId() const;
        ImguiTextureId getTextureId(const Texture& texture) const;
        ImguiTextureId getTextureId(const AssetId& textureId) const;
        ImguiTextureId getTextureId(const AssetId& textureId, const SamplerState& sampler) const;

        void drawUiLine(const vec2& start, const vec2& end, float thickness = 1.0f, Color color = WHITE);
        void drawUiRect(const vec2& position, const vec2& size, Color color, float cornerRadius = 0.0f, float borderThickness = 0.0f, Color borderColor = WHITE);
        void drawUiImage(AssetId textureId, const vec2& position, const vec2& size, Color tint, float cornerRadius = 0.0f, float borderThickness = 0.0f, Color borderColor = WHITE, const SamplerState& sampler = {});
        void drawUiImage(AssetId textureId, const TextureRegion& region, const vec2& position, const vec2& size, Color tint, float cornerRadius = 0.0f, float borderThickness = 0.0f, Color borderColor = WHITE, const SamplerState& sampler = {});
        void drawUiText(const Font& font, string_view text, const vec2& position, float fontSize, Color color = WHITE);
        void drawText(const Font& font, string_view text, const Transform& transform, float fontSize, Color color = WHITE);

        void pushUiClipRect(const vec2& position, const vec2& size);
        void popUiClipRect();

    protected:

        virtual void connect(ModuleConnector*, SystemConnector*) override;

    private:

        RenderModule* m_renderModule;
        SceneSystem* m_sceneSystem;
        AssetSystem* m_assetSystem;

        std::unordered_map<AssetId, Material> m_worldTextMaterials;

        PrimitiveMeshCache m_primitiveMeshCache;
        TransientTopology m_defaultTransientTopology = TransientTopology::Triangles;
        Material m_materialPrimitives;
        std::unordered_map<u32, Material> m_gizmoMaterials;

        Material makePrimitiveMaterial(Color color) const;
        Material& resolvePrimitiveMaterial(Material* material);
        Material& resolveGizmoMaterial(Color color);

    public:

        void renderPrimitiveBatch(const PrimitiveBatch& batch);
        void renderPoint(vec3 pos, Color color);
        void renderLine(vec3 start, vec3 end, Color color);
        void renderTriangle(vec3 pos, vec3 size, Color color);
        void renderTriangle(vec3 a, vec3 b, vec3 c, Color color);
        void renderRectangle(vec3 pos, vec3 size, Color color);
        void renderCircle(vec3 pos, vec3 size, uint segments, Color color);
        void renderNgon(vec3 pos, vec3 size, uint polygons, Color color);
        void renderGrid(vec3 pos, vec3 size, ivec2 resolution, Color color);
        void renderPyramid(vec3 pos, vec3 size, Color color);
        void renderCube(vec3 pos, vec3 size, Color color);
        void renderSphere(vec3 pos, vec3 size, Color color, int segments = 25);
        void renderPolygon(vec3 pos, vec3 size, int rings, int sectors, Color color);
        void renderCylinder(vec3 pos, vec3 size, uint sectors, Color color);
        void renderTorus(vec3 pos, vec3 size, Color color);
        void renderKnot(vec3 pos, vec3 size, Color color);

        void renderPoint(vec3 pos, Material* material = nullptr);
        void renderLine(vec3 start, vec3 end, Material* material = nullptr);
        void renderTriangle(vec3 pos, vec3 size, Material* material = nullptr);
        void renderRectangle(vec3 pos, vec3 size, Material* material = nullptr);
        void renderCircle(vec3 pos, vec3 size, uint segments, Material* material = nullptr);
        void renderNgon(vec3 pos, vec3 size, uint polygons, Material* material = nullptr);
        void renderGrid(vec3 pos, vec3 size, ivec2 resolution, Material* material = nullptr);
        void renderPyramid(vec3 pos, vec3 size, Material* material = nullptr);
        void renderCube(vec3 pos, vec3 size, Material* material = nullptr);
        void renderSphere(vec3 pos, vec3 size, int = 25, Material* material = nullptr);
        void renderPolygon(vec3 pos, vec3 size, int rings, int sectors, Material* material = nullptr);
        void renderCylinder(vec3 pos, vec3 size, uint sectors, Material* material = nullptr);
        void renderTorus(vec3 pos, vec3 size, Material* material = nullptr);
        void renderKnot(vec3 pos, vec3 size, Material* material = nullptr);

        void setClearColor(Color color);

        void renderLightGizmo(vec3 position, vec3 size, Color color);
        void renderCameraGizmo(const Camera& camera, Color color);
        void renderBoundsGizmo(const Bounds& bounds, Color color);

    };

}
