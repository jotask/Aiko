#pragma once

#include "editor/road_editor.h"
#include "road/road_network.h"
#include "road/road_renderer.h"
#include "road/road_layout.h"

#include <layers/layer.h>

#include <aiko_includes.h>

namespace ts
{

    class TrafficSimulator : public aiko::Layer
    {
    protected:
        virtual void init() override;
        virtual void update() override;
        virtual void render() override;
    private:

        aiko::CameraComponent* m_camera = nullptr;

        RoadNetwork m_network;
        RoadLayout m_layout;
        RoadEditor m_editor;

    };

}

