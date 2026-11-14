#!/usr/bin/env sh

set -xue

cmake -B build -G Ninja

cmake --build build --target ia-test -- -j$(nproc)
