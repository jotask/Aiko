#pragma once
#include "vehicle/vehicle_system.h"

#include <imgui.h>
#include <string>
#include <utility>

namespace ts
{
    class MovementSignalEditor
    {
    public:
        void clear()
        {
            m_node  = InvalidNodeId;
            m_draft = {};
            m_phase = 0;
            m_status.clear();
        }
        void renderPanel(NodeId node, const LaneNetwork& network, VehicleSystem& vehicles)
        {
            const auto* active = vehicles.movementSignalProgram(node);
            if (m_node != node)
            {
                clear();
                m_node  = node;
                m_draft = active ? *active : vehicles.automaticSignalProgram(node, network);
            }
            ImGui::SeparatorText("Movement signal program");
            ImGui::TextWrapped("Each phase grants green only to its listed lane movements. Conflicting paths are rejected. Draft edits do not affect live traffic until applied. Cyan stop lines indicate movement signals; selected junction paths show the live aspects.");
            if (active)
            {
                if (!vehicles.movementSignalProgramValid(node))
                    ImGui::TextColored(ImVec4(1, .35f, .35f, 1), "Invalid after network edit: all red. Rebuild and apply.");
                else
                {
                    const auto pos = vehicles.movementSignalPosition(node);
                    ImGui::Text("Live: phase %zu | %s | %.1f s", pos.phase + 1, pos.aspect == JunctionSignal::Green ? "GREEN" : pos.aspect == JunctionSignal::Yellow ? "YELLOW" : "ALL RED", pos.remaining);
                }
            }
            else
                ImGui::TextDisabled("Live controller: legacy A/B groups");
            if (ImGui::Button("Generate protected phases"))
            {
                m_draft = vehicles.automaticSignalProgram(node, network);
                m_phase = 0;
                m_status.clear();
            }
            if (ImGui::Button("Reload live program"))
            {
                m_draft = active ? *active : vehicles.automaticSignalProgram(node, network);
                m_phase = 0;
                m_status.clear();
            }
            ImGui::BeginDisabled(!active);
            if (ImGui::Button("Use legacy A/B signals"))
            {
                vehicles.clearMovementSignalProgram(node);
                active   = nullptr;
                m_status = "Legacy controller selected; all-red transition.";
            }
            ImGui::EndDisabled();
            ImGui::Text("Draft: %zu phases | %.1f s cycle", m_draft.phases.size(), MovementSignalModel::cycleLength(m_draft));
            if (!m_draft.phases.empty())
            {
                m_phase         = std::min(m_phase, m_draft.phases.size() - 1);
                const auto name = "Phase " + std::to_string(m_phase + 1);
                if (ImGui::BeginCombo("Edit phase", name.c_str()))
                {
                    for (std::size_t i = 0; i < m_draft.phases.size(); ++i)
                    {
                        const auto label = "Phase " + std::to_string(i + 1);
                        if (ImGui::Selectable(label.c_str(), i == m_phase))
                            m_phase = i;
                    }
                    ImGui::EndCombo();
                }
            }
            ImGui::BeginDisabled(m_draft.phases.size() >= MovementSignalModel::MaxPhases);
            if (ImGui::Button("Add phase"))
            {
                m_draft.phases.emplace_back();
                m_phase = m_draft.phases.size() - 1;
            }
            ImGui::EndDisabled();
            if (!m_draft.phases.empty())
            {
                ImGui::SameLine();
                if (ImGui::Button("Remove phase"))
                {
                    m_draft.phases.erase(m_draft.phases.begin() + m_phase);
                    m_phase = 0;
                }
            }
            if (!m_draft.phases.empty())
            {
                ImGui::BeginDisabled(m_phase == 0);
                if (ImGui::Button("Move earlier"))
                {
                    std::swap(m_draft.phases[m_phase], m_draft.phases[m_phase - 1]);
                    --m_phase;
                }
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(m_phase + 1 >= m_draft.phases.size());
                if (ImGui::Button("Move later"))
                {
                    std::swap(m_draft.phases[m_phase], m_draft.phases[m_phase + 1]);
                    ++m_phase;
                }
                ImGui::EndDisabled();
                auto& phase = m_draft.phases[m_phase];
                ImGui::PushID(static_cast<int>(m_phase));
                ImGui::SliderFloat("Green (s)", &phase.green, 5, 120, "%.1f");
                ImGui::SliderFloat("Yellow (s)", &phase.yellow, 2, 10, "%.1f");
                ImGui::SliderFloat("All red (s)", &phase.allRed, 1, 10, "%.1f");
                ImGui::TextDisabled("Choose movements for this phase:");
                int i = 0;
                for (const auto& link: network.connections())
                    if (link.nodeId == node)
                    {
                        ImGui::PushID(i++);
                        bool included    = MovementSignalModel::contains(phase, link.id);
                        const auto* from = network.getLane(link.id.from);
                        const auto state = from ? vehicles.signalState(node, *from, link.id) : JunctionSignalState{};
                        const char* turn = link.turnType == LaneTurnType::Left ? "Left" : link.turnType == LaneTurnType::Right ? "Right" : link.turnType == LaneTurnType::UTurn ? "U-turn" : "Through";
                        const auto label = std::string(turn) + " | " + laneLabel(link.id.from) + " > " + laneLabel(link.id.to);
                        if (ImGui::Checkbox(label.c_str(), &included))
                        {
                            if (included)
                                phase.movements.push_back(link.id);
                            else
                                std::erase(phase.movements, link.id);
                        }
                        ImGui::TextColored(state.aspect == JunctionSignal::Green ? ImVec4(.25f, .9f, .4f, 1) : state.aspect == JunctionSignal::Yellow ? ImVec4(1, .8f, .2f, 1) : ImVec4(1, .35f, .35f, 1), "Live: %s", state.aspect == JunctionSignal::Green ? "GREEN" : state.aspect == JunctionSignal::Yellow ? "YELLOW" : "RED");
                        ImGui::PopID();
                    }
                ImGui::PopID();
            }
            const auto error = vehicles.validateSignalProgram(node, m_draft, network);
            if (!error.empty())
                ImGui::TextColored(ImVec4(1, .45f, .3f, 1), "%s", error.c_str());
            else
                ImGui::TextColored(ImVec4(.25f, .9f, .4f, 1), "Valid protected program");
            ImGui::BeginDisabled(!error.empty() || (active && *active == m_draft && vehicles.movementSignalProgramValid(node)));
            if (ImGui::Button("Apply signal program"))
                m_status = vehicles.setMovementSignalProgram(node, m_draft, network) ? "Applied. All-red transition; simulation continues." : "Program rejected";
            ImGui::EndDisabled();
            if (!m_status.empty())
                ImGui::TextWrapped("%s", m_status.c_str());
        }

    private:
        static std::string laneLabel(const LaneId& id)
        {
            return "R" + std::to_string(id.segmentId) + (id.direction == LaneDirection::Forward ? "F" : "B") + " L" + std::to_string(id.index + 1);
        }
        NodeId m_node = InvalidNodeId;
        MovementSignalProgram m_draft;
        std::size_t m_phase = 0;
        std::string m_status;
    };
}
