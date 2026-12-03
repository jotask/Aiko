#pragma once

#include "road/road_network.h"
#include "road/road_renderer.h"

#include <layers/layer.h>

#include <aiko_includes.h>

namespace ts
{

    class TrafficSimulator : public aiko::Layer
    {
    protected:
        virtual void init() override;
        virtual void render() override;
    private:

        RoadNetwork m_network;

    };

}

