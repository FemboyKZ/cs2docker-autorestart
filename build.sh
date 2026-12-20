#!/bin/sh
# Shared by make build, docker compose and CI.
set -e
mkdir -p build
cd build
python3 ../configure.py --enable-optimize --symbol-files
ambuild
