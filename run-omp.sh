#!/usr/bin/env bash

COMMAND=$1

test -n "${COMMAND}" || COMMAND="omp --cwd=/workspace"

REPO_DIR=$(dirname $(realpath $0))

mkdir -p ${REPO_DIR}/agent_env/.tmp/omp-data
mkdir -p ${REPO_DIR}/agent_env/.tmp/workspace
mkdir -p ${REPO_DIR}/agent_env/.tmp/workspace/build

# Empty directories/files to hide stuff:
mkdir -p ${REPO_DIR}/agent_env/.tmp/empty
touch ${REPO_DIR}/agent_env/.tmp/empty/dummy

touch ${REPO_DIR}/review.patch

. ${HOME}/anthropic.env

podman run \
       -it \
       --rm \
       --name ia-dev \
       --userns=keep-id \
       --cap-drop=all \
       --security-opt=no-new-privileges \
       --pids-limit=256 \
       --mount type=bind,source="${REPO_DIR}/agent_env/.tmp/omp-data",target=/omp-data \
       --mount type=bind,source="${REPO_DIR}/agent_env/.tmp/workspace",target=/workspace \
       --mount type=bind,source="${REPO_DIR}/agent_env/AGENTS.md",target=/workspace/AGENTS.md \
       --mount type=bind,source="${REPO_DIR}/CMakeLists.txt",target=/workspace/ia/CMakeLists.txt \
       --mount type=bind,source="${REPO_DIR}/build-tests.sh",target=/workspace/ia/build-tests.sh \
       --mount type=bind,source="${REPO_DIR}/run-tests.sh",target=/workspace/ia/run-tests.sh \
       --mount type=bind,source="${REPO_DIR}/include",target=/workspace/ia/include \
       --mount type=bind,source="${REPO_DIR}/src",target=/workspace/ia/src \
       --mount type=bind,source="${REPO_DIR}/test",target=/workspace/ia/test \
       --mount type=bind,source="${REPO_DIR}/cmake",target=/workspace/ia/cmake \
       --mount type=bind,source="${REPO_DIR}/icon",target=/workspace/ia/icon \
       --mount type=bind,source="${REPO_DIR}/installed_files",target=/workspace/ia/installed_files \
       --mount type=bind,source=${REPO_DIR}/agent_env/.tmp/empty/dummy,target=/workspace/ia/installed_files/contact.txt,ro \
       --mount type=bind,source="${REPO_DIR}/third_party",target=/workspace/ia/third_party \
       --mount type=bind,source="${REPO_DIR}/review.patch",target=/workspace/ia/review.patch,ro \
       -e PI_CODING_AGENT_DIR=/omp-data \
       -e ANTHROPIC_OAUTH_TOKEN \
       -e CLAUDE_CODE_OAUTH_TOKEN \
       --workdir /workspace \
       ia-dev:latest \
       ${COMMAND}
