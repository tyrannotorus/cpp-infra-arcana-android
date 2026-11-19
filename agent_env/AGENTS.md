# Project instructions
The "ia" directory contains the source code and assets for the game Infra Arcana.

The "ia/build" directory either doesn't exist or is not writeable, prefer building in "/workspace/build" instead (another alternative is somewhere in "/tmp")

ia/build-tests.sh and ia/run-tests.sh can give an idea of how to build the game, build the tests, or run the tests, but cannot be used directly as they will attempt to build in "ia/build". You don't have to run the scripts, you can directly interact with cmake.

Git metadata is not available, there is no .git directory inside "ia".

A read-only diff snapshot used for reviewing changes is available at "ia/review.patch". The file may be stale; only read it when asked to review.

# LSP (clangd) setup
clangd is installed. You may use the LSP tool for code navigation (references, definitions, hover) instead of text search.

`/workspace/.omp/lsp.json` registers clangd for this project; create it if missing. omp only auto-detects clangd when the working directory contains a root marker such as `CMakeLists.txt`, which lives in `ia/`, not `/workspace`.

Configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` (e.g. `cmake -S ia -B /workspace/build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) so `compile_commands.json` covers all targets, including `ia-test`. clangd finds `/workspace/build/compile_commands.json` on its own (it searches `build/` under each parent directory of a source file); pass `--compile-commands-dir=<dir>` only when building elsewhere (e.g. `/tmp`).
