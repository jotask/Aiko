#include <stdlib.h>

#include "traffic_simulator.h"

#include <application/application.h>

int main()
{
	aiko::Application app;
	app.pushLayer(std::make_unique<ts::TrafficSimulator>());
	app.run();
	return EXIT_SUCCESS;
}