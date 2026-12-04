#pragma once

#include "lane_pathfinder.h"
#include "types/color.h"

#include <imgui.h>
#include <span>
#include <string>

namespace ts
{
    class RouteInspector
    {
    public:
        void networkChanged(const LaneNetwork& network)
        {
            m_graph.rebuild(network);
            if (m_origin && !m_graph.indexOf(*m_origin))
                m_origin.reset();
            if (m_destination && !m_graph.indexOf(*m_destination))
                m_destination.reset();
            calculate();
        }

        void renderImgui()
        {
            if (!ImGui::Begin("Route Inspector"))
            {
                ImGui::End();
                return;
            }
            ImGui::Text("Graph lanes: %zu", m_graph.vertices().size());
            ImGui::Text("Graph edges: %zu", m_graph.edgeCount());
            ImGui::Checkbox("Show route", &m_showRoute);
            bool changed = selectLane("Origin lane", m_origin);
            changed |= selectLane("Destination lane", m_destination);
            if (ImGui::Button("Clear route"))
            {
                m_origin.reset();
                m_destination.reset();
                changed = true;
            }
            if (changed)
                calculate();
            if (m_route)
            {
                ImGui::Text("Distance: %.2f m", m_route->length);
                ImGui::Text("Lanes: %zu", m_route->lanes.size());
                ImGui::Text("Connections: %zu", m_route->connections.size());
                if (ImGui::CollapsingHeader("Route sequence"))
                    for (const auto& lane: m_route->lanes)
                        ImGui::TextUnformatted(label(lane).c_str());
            }
            else if (m_origin && m_destination)
                ImGui::TextUnformatted("No route: check lane directions and junction connections.");
            else
                ImGui::TextUnformatted("Choose an origin and destination lane.");
            ImGui::End();
        }

        // Template keeps the renderer dependency out of the navigation headers.
        template<class RenderContext>
        void render(RenderContext& ctx, const LaneNetwork& network) const
        {
            if (!m_showRoute)
                return;
            constexpr aiko::Color green{0.20f, 0.95f, 0.35f, 1.0f};
            constexpr aiko::Color red{1.0f, 0.25f, 0.25f, 1.0f};
            constexpr aiko::Color cyan{0.20f, 0.75f, 1.0f, 1.0f};
            if (m_route)
            {
                for (const auto& id: m_route->lanes)
                    if (const auto* lane = network.getLane(id))
                        drawPath(ctx, lane->samples, green);
                for (const auto& id: m_route->connections)
                    if (const auto* connection = network.getConnection(id))
                        drawPath(ctx, connection->samples, green);
            }
            if (m_origin)
                if (const auto* lane = network.getLane(*m_origin); lane && !lane->samples.empty())
                {
                    if (!m_route)
                        drawPath(ctx, lane->samples, cyan);
                    const auto p = lane->samples.front().position;
                    ctx.drawCircle({p.x, p.y, 0.43f}, {0.65f}, 24, cyan);
                }
            if (m_destination)
                if (const auto* lane = network.getLane(*m_destination); lane && !lane->samples.empty())
                {
                    if (!m_route && m_destination != m_origin)
                        drawPath(ctx, lane->samples, red);
                    const auto p = lane->samples.back().position;
                    ctx.drawCircle({p.x, p.y, 0.43f}, {0.65f}, 24, red);
                }
        }

    private:
        static std::string label(const LaneId& id)
        {
            return "S" + std::to_string(id.segmentId) + (id.direction == LaneDirection::Forward ? " / Forward / L" : " / Backward / L") + std::to_string(id.index);
        }

        bool selectLane(const char* name, std::optional<LaneId>& selected)
        {
            bool changed       = false;
            const auto preview = selected ? label(*selected) : std::string("Select lane");
            if (ImGui::BeginCombo(name, preview.c_str()))
            {
                for (const auto& vertex: m_graph.vertices())
                {
                    const bool active = selected && *selected == vertex.id;
                    if (ImGui::Selectable(label(vertex.id).c_str(), active))
                    {
                        selected = vertex.id;
                        changed  = true;
                    }
                    if (active)
                        ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            return changed;
        }

        void calculate()
        {
            m_route.reset();
            if (m_origin && m_destination)
                m_route = LanePathfinder::find(m_graph, *m_origin, *m_destination);
        }

        template<class RenderContext>
        static void drawPath(RenderContext& ctx, std::span<const LaneSample> samples, const aiko::Color& color)
        {
            constexpr float depth     = 0.40f;
            constexpr float halfWidth = 0.20f;
            for (std::size_t i = 1; i < samples.size(); ++i)
            {
                const auto& a = samples[i - 1];
                const auto& b = samples[i];
                const aiko::vec2 na{-a.tangent.y, a.tangent.x};
                const aiko::vec2 nb{-b.tangent.y, b.tangent.x};
                const auto l0 = a.position + na * halfWidth;
                const auto r0 = a.position - na * halfWidth;
                const auto l1 = b.position + nb * halfWidth;
                const auto r1 = b.position - nb * halfWidth;
                ctx.drawTriangle({l0.x, l0.y, depth}, {r0.x, r0.y, depth}, {l1.x, l1.y, depth}, color);
                ctx.drawTriangle({r0.x, r0.y, depth}, {r1.x, r1.y, depth}, {l1.x, l1.y, depth}, color);
            }
        }

        LaneGraph m_graph;
        std::optional<LaneId> m_origin;
        std::optional<LaneId> m_destination;
        std::optional<LaneRoute> m_route;
        bool m_showRoute = true;
    };
}
