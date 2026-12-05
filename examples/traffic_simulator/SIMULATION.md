# TrafficSimulator — simulation foundations

`SimulationWorld` owns the simulation data and shared fixed-step update. The single `TrafficSimulator` executable opens
the graphical editor by default. CLI modes dispatch before constructing the Aiko application and do not initialize its
window or renderer.

## Build and run

From the repository root, using an already configured Aiko build directory (replace `build/all-debug-profiler` as
appropriate):

```sh
cmake --build build/all-debug-profiler --target TrafficSimulator -j 6
find build/all-debug-profiler -type f -name TrafficSimulator -executable
```

Run the binary at the path returned by `find`:

```sh
./TrafficSimulator
./TrafficSimulator --list
./TrafficSimulator --test
./TrafficSimulator --headless --preset 8 --seconds 600 --seed 42 --check --audit roundabout.csv --journeys roundabout_journeys.csv
./TrafficSimulator --headless --scenario my_city.scenario --seconds 3600 --seed 123 --audit city.csv --journeys city_journeys.csv
```

`--seconds` is simulated time (integer seconds, 20 fixed steps per second). `--check` runs additional per-step
invariants and same-path footprint checks; it is deliberately slower. CSV output paths are overwritten. Nonzero exit
codes indicate invalid arguments, load/export failures or regression failures. The same saved definition, seed and
executable should reproduce the same results. Cross-platform floating-point bit reproducibility is not promised.

## Journey lifecycle

Requests are generated independently of whether a vehicle can enter. Random destinations use a seed, source stream
ordinal and request sequence, not a random draw made at admission. Candidate destinations are statically reachable,
compatible endpoints; capacity and current traffic never influence that choice. Explicit destination requests remain
pending if temporarily unreachable. The FIFO head of each source competes for admission in oldest-request order; a
blocked source does not globally block other origins.

A journey can be pending, active, arrived, cancelled, or rejected. Requested = pending + active + arrived + cancelled +
rejected. The `reason` column identifies the last blocking reason or terminal cause. Negative timestamps indicate that
the corresponding event has not occurred. Queue and travel averages in the audit are for **completed** journeys; use
pending/active totals and the individual CSV to assess incomplete demand. `initial_route_m` is the route length at
admission, not a measured final travel distance or free-flow delay estimate. Facility departures are endogenous (created
when service/dwell finishes), and are distinguished by `origin=facility`. An outbound request can remain pending without
a destination until a valid road-exit route exists; its parked visit retains capacity. These are not fixed exogenous
requests for cross-policy comparisons.

Scenario v4 adds the configured seed and initial departure offsets, preserving v1–v3 loading. A scenario remains a
definition rather than a live checkpoint. The GUI seed input applies on the next traffic restart. The restart preserves
pause state and playback speed. Source order and static reachability are part of the demand definition; future
experiments that change topology/connection permissions should use an explicitly shared origin-destination schedule, not
regenerate random demand separately.

## Scope and limits

- This refactor extracts longitudinal integration and lane-change proposal planning. It deliberately retains existing
  IDM, MOBIL, reservation and traffic-control algorithms and the existing lane-change geometry restrictions.
- The integrated `--test` regression suite tests deterministic requests/outcomes, queue conservation, reset behavior,
  cancellation, hard travel limits, STOP/signal/pedestrian models and the existing laboratory scenarios. The same-path
  overlap check is not a full geometric collision oracle; passing does not prove that every possible traffic layout is
  collision-free.
- Each source has a maximum of 10,000 pending requests. Additional requests are explicitly recorded as rejected with
  `queue_limit`. Journey history remains in memory for the run; large-scale persistence and indexed queue/collision
  queries are future work.
- Settings and topology are mutable in the interactive editor; determinism comparisons require identical definitions,
  policies and edit histories. The full policy engine, population, buildings, pedestrians as routed agents and freight
  inventory are later milestones.
