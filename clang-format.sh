#!/usr/bin/env sh

set -eu

files=$(find include/ src/ android/app/src/main/jni/ -type f -name '*.*pp')

clang-format -i -style=file ${files}
