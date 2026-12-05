#pragma once
#include "simulation/policy_experiment.h"

#include <chrono>
#include <imgui.h>
#include <string>

namespace ts
{
    class PolicyExperimentEditor
    {
    public:
        void tick()
        {
            // Avoid an unbounded synchronous simulation loop in the editor.
            // A single heavy tick can still exceed this soft budget.
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5);
            for (unsigned i = 0; i < 64 && m_experiment.running() && std::chrono::steady_clock::now() < deadline; ++i)
                m_experiment.stepPair();
        }
        void render(const RoadNetwork& roads, const TrafficManager& traffic, const LaneNetwork& lanes, const TrafficDemandSystem& demand, const VehicleSystem& vehicles, const LaneConnectionSettings& settings)
        {
            ImGui::SeparatorText("Roundabout policy comparison");
            ImGui::TextWrapped("Compare the current network and demand using outside-only and exit-aware policies. Separate simulation snapshots use the same seed. The live world is unchanged.");
            ImGui::BeginDisabled(m_experiment.running());
            ImGui::SliderInt("Duration (sim minutes)", &m_minutes, 1, 120);
            if (ImGui::Button("Run paired experiment"))
                m_status = m_experiment.start(roads, traffic, lanes, demand, vehicles, settings, static_cast<std::uint64_t>(m_minutes) * 1200) ? "Running paired experiment" : "Register at least one valid roundabout first";
            ImGui::EndDisabled();
            if (m_experiment.running() && ImGui::Button("Cancel experiment"))
            {
                m_experiment.stop();
                m_status = "Cancelled; partial results below";
            }
            if (m_experiment.hasResult())
            {
                ImGui::ProgressBar(static_cast<float>(m_experiment.progress()));
                const auto display = [](const char* label, const SimulationWorld& w)
                {
                    const auto& c = w.demand.journeys().counts();
                    const auto& s = w.statistics.latest();
                    ImGui::SeparatorText(label);
                    ImGui::Text("Requested %llu / arrived %llu", static_cast<unsigned long long>(c.requested), static_cast<unsigned long long>(c.arrived));
                    ImGui::Text("Pending %llu / active %llu", static_cast<unsigned long long>(c.pending), static_cast<unsigned long long>(c.active));
                    ImGui::Text("Cancelled %llu / rejected %llu", static_cast<unsigned long long>(c.cancelled), static_cast<unsigned long long>(c.rejected));
                    ImGui::Text("Mean queue %.1fs / drive %.1fs", c.meanQueue(), c.meanTravel());
                    ImGui::Text("Lane vehicle-s: %.1f outer / %.1f inner", s.ringOuterVehicleSeconds, s.ringInnerVehicleSeconds);
                };
                display("Outside only", m_experiment.outside());
                display("Exit aware", m_experiment.exitAware());
                if (m_experiment.complete())
                    ImGui::TextWrapped(m_experiment.equalDemand() ? "Complete: external demand matches exactly." : "Demand mismatch: do not compare these results.");
                ImGui::InputText("Export prefix", m_prefix, sizeof(m_prefix));
                ImGui::BeginDisabled(!m_experiment.complete());
                if (ImGui::Button("Export comparison CSVs"))
                    m_status = m_experiment.exportCsv(m_prefix) ? "Exported comparison, audit and journey CSVs" : "Export failed or demand mismatch";
                ImGui::EndDisabled();
            }
            if (!m_status.empty())
                ImGui::TextWrapped("%s", m_status.c_str());
        }

    private:
        PolicyExperiment m_experiment;
        int m_minutes      = 10;
        char m_prefix[256] = "roundabout_experiment";
        std::string m_status;
    };
}
