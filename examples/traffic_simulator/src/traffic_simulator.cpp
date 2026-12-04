#include "traffic_simulator.h"

#include "layers/contexts/scene_context.h"
#include "models/mesh_factory.h"

#include <components/camera_component.h>
#include <components/mesh_component.h>

namespace ts
{

    void TrafficSimulator::init()
    {

        scene().clearColor() = aiko::BLACK;

        aiko::CameraComponent* camera = scene().createCamera(aiko::camera::CameraController::Fly, aiko::Camera::CameraType::Orthographic);
        camera->getCamera().position = { 0.0f, 0.0f, 50.0f };

        NodeId a = m_network.addNode({-20.0f, 0.0f});
        NodeId b = m_network.addNode({0.0f, 0.0f});
        NodeId c = m_network.addNode({20.0f, 0.0f});
        NodeId d = m_network.addNode({0.0f, 20.0f});
        NodeId e = m_network.addNode({14.0f,  -12.0f});

        m_network.addSegment(a, b, {.forwardLaneCount = 1, .backwardLaneCount = 1});
        m_network.addSegment(b, c, {.forwardLaneCount = 2, .backwardLaneCount = 2});
        m_network.addSegment(b, d, {.forwardLaneCount = 1, .backwardLaneCount = 0});
        m_network.addSegment(c, e, {.forwardLaneCount = 1, .backwardLaneCount = 1});

    }

    void TrafficSimulator::update()
    {
        m_editor.update();
    }

    void TrafficSimulator::render()
    {
        m_editor.render(renderer());
        RoadRenderer::render(renderer(), m_network, m_editor.settings().renderSettings);
        m_editor.renderImgui();
    }

}

