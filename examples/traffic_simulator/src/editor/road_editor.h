#pragma once

#include "road_editor_settings.h"

#include <cstdint>

namespace aiko
{
    class RenderContext;
}
namespace ts
{

    class RoadEditor
    {
    public:
        void update();
        void render(aiko::RenderContext& ctx);
        void renderImgui();
        const RoadEditorSettings& settings() const { return m_settings; }

    private:

        void renderGrid(aiko::RenderContext& ctx) const;

        RoadEditorSettings m_settings;

        NodeId m_hoveredNodeId = InvalidNodeId;
        NodeId m_selectedNodeId = InvalidNodeId;
        NodeId m_draggedNodeId = InvalidNodeId;
        NodeId m_roadStartNodeId = InvalidNodeId;
        aiko::vec2 m_mouseWorldPosition = {0.0f};
        aiko::vec2 m_dragOffset = {0.0f};
        bool m_isDragging = false;
    };

}
