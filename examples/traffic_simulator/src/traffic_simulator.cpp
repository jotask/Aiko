#include "traffic_simulator.h"

#include "lane/lane_network_builder.h"
#include "lane/lane_renderer.h"
#include "layers/contexts/render_context.h"
#include "layers/contexts/scene_context.h"
#include "models/mesh_factory.h"
#include "road/road_layout_builder.h"

#include <components/camera_component.h>
#include <components/mesh_component.h>

namespace ts
{

    void TrafficSimulator::init()
    {

        scene().clearColor() = aiko::BLACK;

        m_camera = scene().createCamera(aiko::camera::CameraController::Static, aiko::Camera::CameraType::Orthographic);
        m_camera->getCamera().position = { 0.0f, 0.0f, 50.0f };
        m_camera->getCamera().target = { 0.0f, 0.0f, 0.0f };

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
        m_editor.update(
            input(),
            m_network,
            m_layout,
            m_camera->getCamera(),
            renderer().getRenderSize());
    }

    void TrafficSimulator::render()
    {
        const RoadEditorSettings& settings =
            m_editor.settings();

        m_layout = RoadLayoutBuilder::build(
            m_network,
            settings.junctionCornerRadius);

        m_laneNetwork = LaneNetworkBuilder::build(
            m_layout,
            settings.laneConnectionSettings);

        m_editor.renderGrid(renderer());

        RoadRenderer::render(
            renderer(),
            m_network,
            m_layout,
            settings.renderSettings);

        m_editor.render(
            renderer(),
            m_network,
            m_layout);

        if (settings.showLaneNetwork)
        {
            LaneRenderer::render(
                renderer(),
                m_laneNetwork);
        }

        if (settings.showLaneConnections)
        {
            LaneRenderer::renderConnections(
                renderer(),
                m_laneNetwork);
        }

        m_editor.renderImgui(m_network);
    }

}

