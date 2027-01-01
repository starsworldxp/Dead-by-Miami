#!/bin/sh
# Works out all lighting, people and sounds on a PC and writes them to maps/.  usage: run.sh [quality 0.1-1]
set -e
cd "$(dirname "$0")/../.."
mkdir -p maps build
cc -O3 -march=native -ffast-math -w tools/bake/bake.c -o build/bake -lm -lpthread
build/bake maps all "${1:-0.3}"
