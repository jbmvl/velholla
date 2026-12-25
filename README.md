# Velholla

**Valhalla, for people who ride bikes.** *Vélo* is French for bicycle, *holla* is what you shout at the top of the pass.

> [!IMPORTANT]
> Velholla is a **modified, unofficial fork** of [Valhalla](https://github.com/valhalla/valhalla), based on release **3.9.3** plus the later fixes of its `master` branch. It is not affiliated with or endorsed by the Valhalla project. Please do not report problems met here to them. Nearly all of the code is the work of the [Valhalla contributors](AUTHORS), under the same [MIT License](COPYING).

## Why this fork

Velholla comes from a long-distance cycling project that asks Valhalla for routes of hundreds of kilometers across Europe. This table lists what got in the way and what was done about it. Everything is optional: requests and configurations written for Valhalla keep working, and the tile format is the same.

| What went wrong | Why, in Valhalla | What Velholla does |
| --- | --- | --- |
| **Shortcuts down hiking trails.** On a pass, the route cuts the hairpins by a footpath, even for a road bike. | The bicycle cost adds up small penalties. A trail ends up costing about as much as a road, so the time saved by the cut decides. `use_roads` and `avoid_bad_surfaces` do not change that. | `use_main_roads`, `use_unpaved`, `use_trails`: the kind of way *multiplies* the cost. Trails are never forbidden, some places have no other access. |
| **No way to say "not too steep" or "follow the signed routes".** | `use_hills` is a general preference, with no limit in percent. A signed route is only 5 % cheaper, and nothing changes that. | `max_slope` and `use_bike_network`. |
| **Areas to avoid are all or nothing.** | `exclude_polygons` closes polygons, and a location inside of one cannot be reached. | `zones`: polygon, circle or corridor along a line, closed or only more expensive. A location in a closed zone stays reachable. |
| **Ferries nobody asked for.** | `use_ferry: 0` is a strong penalty, not a refusal, and there is no way to choose one ferry. | `allowed_ferries`: the ferries the route may board, by OSM way id. The others are closed, unless there is no other way. |
| **Ferries that cannot be boarded.** | Many ferry ways of OpenStreetMap end at a terminal that no street reaches, or that only a footway does. | `ferry_terminal_link_distance` links those terminals when the graph is built. The bicycle may be walked to a ferry that was listed. |
| **Several calls for one route.** | `/route` does not give the surface, road class or time of each way. They take a second call to `trace_attributes`, matched back to the route by the client. | `edge_attributes`: they come with the route, along with its ferries. |
| **Too much climbing.** Cliffs under bridges, mountains over tunnels, noise from the terrain. | The elevation of the ground is returned as it is, whatever the road does. | `elevation_smoothing`: smoothed along the route, straight over bridges and through tunnels, with capped grades. The leg gives the matching `elevation_gain` and `elevation_loss`. |
| **An elevation that does not match the map.** | Only `hgt` tiles can be read. | `additional_data.elevation_terrarium` reads Terrarium WebP tiles, which many 3D maps use. |
| **Slow long routes.** | The search assumes that every road could be ridden at twice the cycling speed, and explores a lot for nothing. | A tighter bound under a riding profile. It is an approximation: the paths found cost up to about 1 % more. |
| **A factor applied to too much of a road.** | With `linear_cost_factors` on a part of an edge, more than the part that is traversed was counted. | Fixed. |
| **A graph that needs a lot of disk to build.** | Temporary files stay until the end, and tiles exist twice while the archive is written. | They are freed as soon as possible, see [below](#building-a-graph-with-less-disk). |

### What it changes on real roads

Twelve descents of Alpine passes, measured on the same server and the same graph with `scripts/bike_bench/bench.mjs`. "Trails" adds up tracks, paths, footways and steps.

| Profile | Trails with the usual options | Trails with a riding profile | Total distance |
| --- | --- | --- | --- |
| Main roads | 16.7 km | 0.3 km | 411 → 451 km |
| Small roads | 19.5 km | 0.7 km | 411 → 452 km |
| Gravel | 161.5 km | 87.0 km | 365 → 407 km |

Known limits: a few trails remain on longer crossings, on the Simplon and the Ventoux for example, and the factors were tuned on the Alps only.

### Could this go upstream?

Maybe one day, in small independent pull requests. **It is not ready.** The code was written with the help of an AI and has not been reviewed by a C++ developer yet. Valhalla [accepts AI-assisted work](#generative-ai-usage) if a person understands every line and writes the description of the pull request.

| Candidate | Code | Tests | To settle first |
| --- | --- | --- | --- |
| `linear_cost_factors` fix | `valhalla/sif/dynamiccost.h` | `gurka_linear_feature_factors` | Nothing known: the best first one, small and useful to everyone. |
| `edge_attributes` | `src/tyr/route_serializer_valhalla.cc` | `gurka_edge_attributes` | Names of the fields, overlap with `trace_attributes`. |
| Less disk to build | `src/mjolnir/util.cc`, `scripts/valhalla_build_extract` | `test_valhalla_build_extract.py` | Little: `--move` is separate from the rest. |
| Elevation smoothing | `src/tyr/elevation_profile.cc` | `elevation_profile`, `gurka_elevation` | Whether this belongs in the engine or in the client. |
| Terrarium tiles | `src/skadi/terrarium.cc` | `terrarium` | A new dependency, libwebp. |
| Zones | `src/loki/zones.cc` | `gurka_zones` | Overlap with `exclude_polygons` and `linear_cost_factors`. |
| Ferries | `src/mjolnir/ferry_terminals.cc`, `src/sif/bicyclecost.cc`, `valhalla/sif/dynamiccost.h` | `gurka_allowed_ferries`, `gurka_ferry_connections` | It touches the access rules, and it adds ways that OpenStreetMap does not have. |
| Riding profiles | `src/sif/bicyclecost.cc` | `gurka_bicycle_profile` | The most debatable: a second cost model next to the current one, tuned on one region, with an approximate search bound. |

## Using it

The options are described in the [route API reference](docs/docs/api/route/api-reference.md), the exact list of changes is in the [changelog](CHANGELOG.md) under *Unreleased*, and [this comparison](https://github.com/jbmvl/velholla/compare/907fb2291...master) shows every modified line.

```json
{
  "locations": [{ "lat": 45.188, "lon": 5.724 }, { "lat": 45.064, "lon": 6.032 }],
  "costing": "bicycle",
  "costing_options": {
    "bicycle": { "use_main_roads": 0, "use_unpaved": 0, "use_trails": 0, "allowed_ferries": [] }
  },
  "zones": [
    {
      "type": "Feature",
      "geometry": { "type": "Point", "coordinates": [5.834, 45.054] },
      "properties": { "radius": 1000 }
    }
  ],
  "edge_attributes": true
}
```

A Docker image (amd64) is built from the `master` branch: `ghcr.io/jbmvl/velholla:latest`. The programs inside keep their `valhalla_*` names.

### Building a graph with less disk

```
scripts/bike_bench/build_graph.sh config.json region.osm.pbf --drop-input
```

The script keeps only the OSM data the graph needs, frees each temporary file after its last use, and moves the tiles into the archive instead of copying them. On a part of the Alps (412 MB of OSM data), the peak goes from 2.2 GB to 1.2 GB. It needs [osmium-tool](https://osmcode.org/osmium-tool/). `--drop-input` deletes the OSM file once it is filtered.

The rest of this page is the README of Valhalla.

---




     ██▒   █▓ ▄▄▄       ██▓     ██░ ██  ▄▄▄       ██▓     ██▓    ▄▄▄
    ▓██░   █▒▒████▄    ▓██▒    ▓██░ ██▒▒████▄    ▓██▒    ▓██▒   ▒████▄
     ▓██  █▒░▒██  ▀█▄  ▒██░    ▒██▀▀██░▒██  ▀█▄  ▒██░    ▒██░   ▒██  ▀█▄
      ▒██ █░░░██▄▄▄▄██ ▒██░    ░▓█ ░██ ░██▄▄▄▄██ ▒██░    ▒██░   ░██▄▄▄▄██
       ▒▀█░   ▓█   ▓██▒░██████▒░▓█▒░██▓ ▓█   ▓██▒░██████▒░██████▒▓█   ▓██▒
       ░ ▐░   ▒▒   ▓▒█░░ ▒░▓  ░ ▒ ░░▒░▒ ▒▒   ▓▒█░░ ▒░▓  ░░ ▒░▓  ░▒▒   ▓▒█░
       ░ ░░    ▒   ▒▒ ░░ ░ ▒  ░ ▒ ░▒░ ░  ▒   ▒▒ ░░ ░ ▒  ░░ ░ ▒  ░ ▒   ▒▒ ░
         ░░    ░   ▒     ░ ░    ░  ░░ ░  ░   ▒     ░ ░     ░ ░    ░   ▒
          ░        ░  ░    ░  ░ ░  ░  ░      ░  ░    ░  ░    ░  ░     ░  ░
         ░



Valhalla is an open source routing engine and accompanying libraries for use with OpenStreetMap data. Valhalla also includes tools like time+distance matrix computation, isochrones, elevation sampling, map matching and tour optimization (Travelling Salesman).

## Build Status

| Linux | macOS | Windows | Code Coverage | Timezone DB |
| ----- | ----- | ------- | ------------- | ----------- |
| [![Build Linux](https://github.com/valhalla/valhalla/actions/workflows/linux.yml/badge.svg)](https://github.com/valhalla/valhalla/actions/workflows/linux.yml) | [![Build OSX](https://github.com/valhalla/valhalla/actions/workflows/osx.yml/badge.svg)](https://github.com/valhalla/valhalla/actions/workflows/osx.yml) | [![Build Windows](https://github.com/valhalla/valhalla/actions/workflows/windows.yml/badge.svg)](https://github.com/valhalla/valhalla/actions/workflows/windows.yml) | [![codecov](https://codecov.io/gh/valhalla/valhalla/branch/master/graph/badge.svg)](https://codecov.io/gh/valhalla/valhalla) | [![timezone_db](https://img.shields.io/badge/tzdb%20version-2025c-blue.svg)](https://github.com/valhalla/valhalla/actions/workflows/publish_tz_db.yml) |

## Generative AI usage

While we absolutely accept AI usage for Valhalla (and its related projects), we require the following guidelines to be followed:

1. The human developer understood every line of code written and verifies that the proposed implementation is actually working
2. PR description (re-)written by a human is non-negotiable
3. contrived AI logic with weird generic variable names should be rewritten to match human perception
4. non-obvious code changes should be commented on _inline_ (not in the PR description!)

2\. & 3. are pretty subjective, where we have a lot more patience. However, PRs ignoring these guidelines entirely, might be closed without further notice. And the worst offenders might get blocked from the Valhalla organization.

## License

Valhalla, and all of the projects under the Valhalla organization, use the [MIT License](https://github.com/valhalla/valhalla/blob/master/COPYING).  Avatar/logo by [Jordan](https://www.jaykaydraws.com/portfolio). 

OpenStreetMap data in the `./test/data` is licensed under [ODbL](https://opendatacommons.org/licenses/odbl/) and [copyrighted](https://www.openstreetmap.org/copyright) by OSM contributors. Additional information on licenses and other requirements concerning the data sources most frequently used by Valhalla can be found in [the docs](https://valhalla.github.io/valhalla/contributing/data/data-sources/).

## Overview

There are several key features that we hope can differentiate the Valhalla project from other routing and network analysis engines. They are:

- Open source software, on open source data with a very liberal license. Should allow for transparency in development, encourage contribution and community input, and foster use in other projects.
- Tiled hierarchical data structure. Should allow users to have a small memory footprint on memory constrained devices, enable offline routing, provide a means for regional extracts and partial updates.
- Dynamic, runtime costing of edges and vertices within the graph via a plugin architecture. Should allow for customization and alternate route generation.
- C++ based API. Should allow for cross compilation of the various pieces to enable routing on offline portable devices.
- A plugin based narrative and manoeuvre generation architecture. Should allow for generation that is customized either to the administrative area or to the target locale.
- Multi-modal and time-based routes. Should allow for mixing auto, pedestrian, bike and public transportation in the same route or setting a time by which one must arrive at a location.

## Demo Server

[FOSSGIS e.V.](https://fossgis.de) hosts a demo server which is open to the public and includes a full planet graph with an [open-source web app](https://github.com/gis-ops/valhalla-app) on <https://valhalla.openstreetmap.de>. The HTTP API is accessible on a slightly different subdomain, e.g. <https://valhalla1.openstreetmap.de/isochrone>. Usage of the demo server follows the usual fair-usage policy as OSRM & Nominatim demo servers (somewhat enforced by [rate limits](https://github.com/valhalla/valhalla/discussions/3373#discussioncomment-1644713)).

> [!NOTE]
> In case you **publish apps to end users** (be it mobile, web or desktop) which request to the public demo server, we'd ask you to let us know via Github Discussions and to include an identifying `X-Client-Id` request header, e.g. `X-Client-Id: newroutingapp.io`.

## Platform Compatibility

Valhalla is fully functional on all modern 32-/64-bit Linux, MacOS, Windows, iOS and Android distributions. Graphs built on one platform can be consumed by any other platform.

## Organization

The Valhalla organization is comprised of several library modules each responsible for a different function. The layout of the various modules is as follows:

- [Midgard](https://github.com/valhalla/valhalla/tree/master/valhalla/midgard) - Basic geographic and geometric algorithms for use in the various other projects.
- [Baldr](https://github.com/valhalla/valhalla/tree/master/valhalla/baldr) - The base data structures for accessing and caching tiled route data.
- [Sif](https://github.com/valhalla/valhalla/tree/master/valhalla/sif) - Library used in costing of graph nodes and edges. This can be used as input to `loki` and `thor`.
- [Skadi](https://github.com/valhalla/valhalla/tree/master/valhalla/skadi) - Library and service for accessing elevation data. This can be used as input to `mjolnir` or as a standalone service.
- [Mjolnir](https://github.com/valhalla/valhalla/tree/master/valhalla/mjolnir) - Tools for turning open data into Valhalla graph tiles.
- [Loki](https://github.com/valhalla/valhalla/tree/master/valhalla/loki) - Library used to search graph tiles and correlate input locations to an entity within a tile. This correlated entity (edge or vertex) can be used as input to `thor`.
- [Meili](https://github.com/valhalla/valhalla/tree/master/valhalla/meili) - Library used to for map-matching.
- [Thor](https://github.com/valhalla/valhalla/tree/master/valhalla/thor) - Library used to generate a path through the graph tile hierarchy.  This path and attribution along the path can be used as input to `odin`.
- [Odin](https://github.com/valhalla/valhalla/tree/master/valhalla/odin) - Library used to generate manoeuvres and narrative based on a path. This set of directions information can be used as input to `tyr`.
- [Tyr](https://github.com/valhalla/valhalla/tree/master/valhalla/tyr) - Service used to handle http requests for a route communicating with all of the other valhalla APIs. The service will format output from `odin` and support json (and eventually protocol buffer) output.
- [Tools](https://github.com/valhalla/valhalla/tree/master/src) - A set command line tools that exercise bits of functionality from the library components above and provide the basis for quality testing and performance benchmarking.
- [Demos](https://github.com/valhalla/demos) - A set of demos which allows interacting with the service and APIs.

## Documentation

Documentation is stored in the `docs/` folder in this GitHub repository. It can be viewed at [valhalla.github.io/valhalla](https://valhalla.github.io/valhalla).

## Installation

For more information on binaries, see [Command Line Tools](#command-line-tools) section below and the [docs](https://valhalla.github.io/valhalla).

### From source

If you want to build Valhalla from source, follow the [documentation](https://valhalla.github.io/valhalla/start/building/).

### With docker

[![Test & Publish Docker image](https://github.com/valhalla/valhalla/actions/workflows/docker-build.yml/badge.svg)](https://github.com/orgs/valhalla/packages?repo_name=valhalla)

To run Valhalla locally or your own server, we recommend using one of our [Docker images](https://github.com/orgs/valhalla/packages), see the [README](https://github.com/valhalla/valhalla/blob/master/docker/README.md).

### Via Python bindings

[![pyvalhalla version](https://img.shields.io/pypi/v/pyvalhalla?label=pyvalhalla)](https://pypi.org/project/pyvalhalla/)

We publish our (very) high-level Python bindings to PyPI with [`pyvalhalla`](https://pypi.org/project/pyvalhalla/).

The Python packages don't only contain the Python bindings, they also provide access to the C++ executables, e.g. in the form of `python -m valhalla valhalla_build_tiles -h`. For more details, see the [Python README](https://valhalla.github.io/valhalla/bindings/python/).

To install the native C++ executables one doesn't even need to have root permissions or even have Python installed. Simply download the desired wheel from [PyPI](https://pypi.org/project/pyvalhalla), extract it with e.g. `unzip` and run the included `valhalla/bin/<binary>` directly.

### Via NodeJS bindings

[![npm version](https://img.shields.io/npm/v/@valhallajs/valhallajs/latest?label=@valhallajs/valhallajs@latest)](https://www.npmjs.com/package/@valhallajs/valhallajs) [![npm version](https://img.shields.io/npm/v/@valhallajs/valhallajs/weekly?label=@valhallajs/valhallajs@weekly)](https://www.npmjs.com/package/@valhallajs/valhallajs)

We provide high-level NodeJS binding:

```bash
npm install @valhallajs/valhallajs
```

For more details, see the [NodeJS README](https://github.com/valhalla/valhalla/blob/master/src/bindings/nodejs/README.md).

### Via Rust bindings

[![crates.io version](https://img.shields.io/crates/v/valhalla?label=valhalla)](https://crates.io/crates/valhalla)

We publish Rust bindings to crates.io with [`valhalla`](https://crates.io/crates/valhalla), which builds Valhalla from source:

```bash
cargo add valhalla
```

For more details, see the [Rust README](https://github.com/valhalla/valhalla/blob/master/src/bindings/rust/README.md).

## Contributing

We :heart: contributions to Valhalla. They could be non-technical, e.g. translations into other languages (see [`locales/`](https://github.com/valhalla/valhalla/tree/master/locales)) or documentation improvements, or technical ones like bug fixes or feature implementations. It's important to open an issue before setting out to work on a PR.

Ideally, get familiar with our [Contribution guidelines](https://github.com/valhalla/valhalla/blob/master/CONTRIBUTING.md) first.

## Command Line Tools

> [!TIP]
> Easily install various Valhalla command line tools like `valhalla_build_tiles` or `valhalla_service` with the [Python bindings](https://valhalla.github.io/valhalla/bindings/python/).

### `valhalla_service` aka one-shot mode

If you can't (e.g. Windows Server) or don't want to have the full-fledged HTTP API running, you can have the (almost) exact same behavior with the 'valhalla_service' executable in so-called "one-shot" mode. It's simple, just pass the config file, the action (route, isochrone, matrix etc) and the stringified JSON request (or alternatively a file containing the request to circumvent shell command length issues):

```
valhalla_service valhalla.json isochrone '{"locations":[{"lat":42.552448,"lon":1.564865}],"costing":"auto","contours":[{"time":10,"color":"ff0000"}], "show_locations":true}'
# Alternatively you can pass a file with the same contents
valhalla_service valhalla.json isochrone isochrone_request.txt
```

It's important to note that all Valhalla logs for one-shot mode are piped to `stderr` while the actual JSON response will be in `stdout`. To completely silence the logs, pass `type: ""` to `midgard.logging` in the config file.

### Batch Script Tool

- [Batch Run_Route](https://github.com/valhalla/valhalla/blob/master/run_route_scripts/README.md)

## Related projects

The following projects are open-source and built with the intention to make it easier to use Valhalla and its features:

- [**OpenStreetMapSpeeds**](https://github.com/OpenStreetMapSpeeds/): A project conflating open GPS data to improve Valhalla's speed classification. The current JSON is from early 2022 and can be downloaded [here](https://raw.githubusercontent.com/OpenStreetMapSpeeds/schema/master/default_speeds.json) and used by setting the path in the `mjolnir.default_speeds_config` config option.
- [**valhalla-operator**](https://github.com/itayankri/valhalla-operator): A k8s operator to deploy and manage Valhalla.
- [**valhalla-app**](https://github.com/gis-ops/valhalla-app): A React based web app for Valhalla, powering <https://valhalla.openstreetmap.de/>.
- [**valhalla-qgis-plugin**](https://github.com/gis-ops/valhalla-qgis-plugin): A QGIS plugin for Valhalla, also available in the [official QGIS plugin store](https://plugins.qgis.org/plugins/valhalla/), featuring built-in `valhalla_service` and `valhalla_build_tiles`.
- [**routingpy**](https://github.com/gis-ops/routingpy): A Python client for most open-source routing engines, including Valhalla, with a common interface for all engines. Available on [PyPI](https://pypi.org/project/routingpy/).
- [**routingjs**](https://github.com/gis-ops/routingjs): A TypeScript client for most open-source routing engines, including Valhalla, with a common interface for all engines. Available as engine-specific packages on [npm](https://www.npmjs.com/package/@routingjs/valhalla).
- [**Valhalla_jll.jl**](https://github.com/JuliaBinaryWrappers/Valhalla_jll.jl): Valhalla binaries shipped for Julia.
- [**valhalla-mobile**](https://github.com/Rallista/valhalla-mobile): A wrapper library for valhalla on iOS (Swift) and (Android) Kotlin. Released through Swift Package Manager and Maven Central.
