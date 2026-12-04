#pragma once

#include "editor/lane_connection_editor.h"
#include "editor/road_editor.h"
#include "lane/lane_network.h"
#include "road/road_layout.h"
#include "road/road_network.h"
#include "road/road_renderer.h"
#include "traffic/traffic_manager.h"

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
        LaneNetwork m_laneNetwork;
        RoadEditor m_editor;
        TrafficManager m_trafficManager;
        LaneConnectionEditor m_laneConnectionEditor;
    };

}
