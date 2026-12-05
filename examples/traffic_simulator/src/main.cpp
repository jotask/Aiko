#include <stdlib.h>

#include "traffic_simulator.h"
#include "simulation/simulation_cli.h"

#include <application/application.h>

int main(int argc, char** argv)
{
    // Batch experiments and regression tests must never initialize the GUI.
    if (argc > 1)
        return ts::runSimulationCli(argc, argv);

	aiko::Application app;
	app.pushLayer(std::make_unique<ts::TrafficSimulator>());
	app.run();
	return EXIT_SUCCESS;
}
