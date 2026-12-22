#!/bin/bash
# Build a tile archive with as little disk as possible:
#   build_graph.sh <config.json> <input.osm.pbf> [--drop-input]
#
# 1. keep only the OSM objects lua/graph.lua and the admin builder read (about a third of the file),
# 2. build the admin database, if the config names one that does not exist yet, then the tiles,
# 3. move the tiles into mjolnir.tile_extract.
#
# The filter also leaves out ways without a highway tag that the parser would keep by accident, such as
# a demolished road still tagged service=driveway.
#
# --drop-input deletes the downloaded OSM file once it is filtered. Not kept by the filter, so not
# usable with this script: bike share stations, platforms and landmarks.
set -euo pipefail

config=$1
input=$2
drop=${3:-}
bin=${VALHALLA_BIN:-}
here=$(cd "$(dirname "$0")" && pwd)

read_config() { python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["mjolnir"].get(sys.argv[2]) or "")' "$config" "$1"; }
tile_dir=$(read_config tile_dir)
admin=$(read_config admin)
extract=$(read_config tile_extract)
[ -n "$extract" ] || { echo "mjolnir.tile_extract is not set" >&2; exit 1; }
[ ! -e "$extract" ] || { echo "$extract already exists" >&2; exit 1; }

mkdir -p "$tile_dir"
filtered=$tile_dir/filtered.osm.pbf
osmium tags-filter --overwrite -o "$filtered" "$input" \
  w/highway w/route=ferry,shuttle_train \
  r/type=restriction,connectivity r/restriction r/restriction:conditional \
  r/route=road,bicycle,mtb r/highway=pedestrian \
  r/boundary=administrative
if [ "$drop" = --drop-input ]; then rm "$input"; fi

if [ -n "$admin" ] && [ ! -e "$admin" ]; then "${bin}valhalla_build_admins" -c "$config" "$filtered"; fi
# in two runs, the OSM data is no longer read from constructedges on
"${bin}valhalla_build_tiles" -c "$config" --end buildareas "$filtered"
rm "$filtered"
"${bin}valhalla_build_tiles" -c "$config" --start constructedges
"$here/../valhalla_build_extract" -c "$config" --move
