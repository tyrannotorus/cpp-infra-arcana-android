# Project instructions
The "ia" directory contains the source code and assets for the game Infra Arcana.

The "ia/build" directory either doesn't exist or is not writeable, prefer building in "/workspace/build" instead (another alternative is somewhere in "/tmp")

ia/build-tests.sh and ia/run-tests.sh can give an idea of how to build the game, build the tests, or run the tests, but cannot be used directly as they will attempt to build in "ia/build". You don't have to run the scripts, you can directly interact with cmake.

Git metadata is not available, there is no .git directory inside "ia".

A read-only diff snapshot used for reviewing changes is available at "ia/review.patch". The file may be stale; only read it when asked to review.

When writing test cases, don't hard-code expected values that depend on tunable game data or balance constants (e.g. monster HP, item damage, spell costs, map generation geometry) that the test doesn't set itself. Prefer setting that state explicitly in the test setup and asserting results derived from it. Referencing named constants is fine when testing how a value is used. Literals for pure logic (geometric math such as distances and lines, indexing, algorithm results on test-constructed input) are fine.

The project uses a line max length of 100 characters in the source code.

Do not use `using` declarations or `using namespace` directives to bring names into scope (e.g. `using foo::Bar;`, `using namespace foo;`); always qualify names with their namespace explicitly (`foo::Bar`). Type aliases (`using Foo = ...;`) are fine.

# LSP (clangd) setup
clangd is installed. You may use the LSP tool for code navigation (references, definitions, hover) instead of text search.

`/workspace/.omp/lsp.json` registers clangd for this project; create it if missing. omp only auto-detects clangd when the working directory contains a root marker such as `CMakeLists.txt`, which lives in `ia/`, not `/workspace`.

Configure with `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` (e.g. `cmake -S ia -B /workspace/build -G Ninja -DCMAKE_EXPORT_COMPILE_COMMANDS=ON`) so `compile_commands.json` covers all targets, including `ia-test`. clangd finds `/workspace/build/compile_commands.json` on its own (it searches `build/` under each parent directory of a source file); pass `--compile-commands-dir=<dir>` only when building elsewhere (e.g. `/tmp`).
