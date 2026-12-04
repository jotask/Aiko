aiko_collect_target_sources(EXAMPLE_TRAFFIC_SIMULATOR_SRC "${CMAKE_CURRENT_SOURCE_DIR}/src")

source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR}/src FILES ${EXAMPLE_TRAFFIC_SIMULATOR_SRC})

add_executable(TrafficSimulator ${EXAMPLE_TRAFFIC_SIMULATOR_SRC})

target_link_libraries(TrafficSimulator PRIVATE Aiko imgui magic_enum)

target_include_directories(TrafficSimulator PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src)

aiko_apply_defaults(TrafficSimulator)

aiko_add_example(TrafficSimulator)
