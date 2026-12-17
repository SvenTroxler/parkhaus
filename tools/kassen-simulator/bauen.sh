#!/bin/sh
# Baut den Kassen-Simulator (Linux / macOS)
cd "$(dirname "$0")"
SRC=../../lib/parksystem/src
g++ -std=gnu++17 -Wall -O1 -I"$SRC" kassen_simulator.cpp "$SRC/kasse.cpp" "$SRC/kassen_api.cpp" "$SRC/json.cpp" \
  -o kassen_simulator -pthread && echo "OK: $(pwd)/kassen_simulator"
