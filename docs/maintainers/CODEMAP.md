# Code map

Status: **maintainer aid**. CodeGraph is the queryable index; this page is the
short human map. Prefer a CodeGraph query over a grep/read loop.

## Query the index first

The worktree has a local CodeGraph index (`.codegraph/`, self-ignored). It is
not committed and each checkout can rebuild it:

```sh
codegraph init -y --local-only .
codegraph status
codegraph explore "process run spawn prepare args"
codegraph node "Runtime::handle_scheme"
codegraph query "window state"
```

Use `codegraph explore` with a bag of symbol or file names. It returns the
verbatim source of the relevant symbols plus call paths, which is usually
cheaper than opening whole files.

## Repository

| Path | Contents |
|---|---|
| `runtime/` | C++17 runtime: core, PAL, modules, ops, tests |
| `runtime/ops/` | Operation definitions; the source of generated code and docs |
| `runtime/src/core/` | Runtime, JSON, policy, manifest, app dirs, asset packs |
| `runtime/src/modules/` | Core and standard modules (`process`, `fs`, `dialog`, `menu`, ...) |
| `runtime/src/pal/` | Platform layers: `macos/`, `linux/`, `windows/`, `android/`, `ios/` |
| `runtime/include/tureen/` | Internal C ABI: `pal.h` (core) and `pal_modules.h` (module services) |
| `runtime/tests/` | Unit and property tests against the fake PAL and real POSIX calls |
| `runtime/ci/` | CI scripts, release output, packaging and evidence helpers |
| `cli/src/` | `tureen` CLI: dev, build, migrate, permissions, publish, release tool |
| `cli/shims/tauri/src/` | Source-compatible `@tauri-apps/*` shims |
| `sdk/api/src/` | TypeScript SDK; generated except `core.ts` |
| `docs/reference/` | Generated operation reference; do not edit |
| `specs/` | Product, core, security, devloop and agent specifications |

## Runtime entry points

| Symbol or file | Use it for |
|---|---|
| `runtime/src/core/runtime.cpp` | IPC dispatch, scheme routing, windows, grants, events |
| `Runtime::handle_scheme` | `tureen://app` requests and `/__tureen/` routes |
| `Runtime::handle_close` | Window close, grant cleanup |
| `runtime/src/core/manifest.cpp` | `tureen.json` parsing; unknown keys are errors |
| `runtime/src/core/app_dirs.cpp` | `$APPDATA`, `$RESOURCE`, `$EXEDIR` and scope variables |
| `runtime/src/core/policy.h` | Capabilities, scopes, deny-wins |
| `runtime/src/modules/std_modules.h` | `ModuleConfig`, `StdContext`, command templates |
| `runtime/src/modules/process_module.cpp` | `process.run`, `spawn`, `write`, `kill`; argv preparation |
| `runtime/src/modules/desktop_modules.cpp` | dialog, shell, menu, dragdrop, tray, notification |
| `runtime/src/modules/fs_modules.cpp` | fs operations and read cap |
| `runtime/src/pal/macos/pal_cocoa.mm` | NSWindow, WKWebView, scheme task, app lifecycle |
| `runtime/src/pal/macos/pal_cocoa_modules.mm` | macOS dialogs, menus, tray, notifications, drops |
| `runtime/tools/opgen.cpp` | Generates ops tables, TS SDK and reference docs |

## CLI and shims

| Symbol or file | Use it for |
|---|---|
| `cli/src/build.cpp` | `.app` staging, Info.plist, asset pack, archive |
| `cli/src/macos_build.h` | macOS app layout, Mach-O signing order, DMG creation and notarization |
| `cli/src/migrate.cpp` | Tauri/Electron migration report and manifest mapping |
| `cli/src/migrate_tauri.cpp` | Rust source scan, plugin table, capability mapping |
| `cli/shims/tauri/src/window.ts` | Window API shim; no-op list lives here |
| `cli/shims/tauri/src/core.ts` | `invoke`, `convertFileSrc`, `loadFileSrc` |
| `cli/shims/tauri/src/menu.ts` | Menu classes and click dispatch |
| `cli/shims/tauri/src/plugin-opener.ts` | `openPath`, `revealItemInDir` |
| `cli/shims/tauri/src/plugin-window-state.ts` | Window-state shim |
| `sdk/api/src/core.ts` | Hand-written bridge helpers; safe to extend |

## Generated files

Never edit these by hand:

- `runtime/src/generated/ops.cpp`
- `sdk/api/src/api.ts`, `commands.ts`, `events.ts` (leave `core.ts` alone)
- `docs/reference/`

Change `runtime/ops/*.json` or the definitions they reference, then run:

```sh
cmake --build build --target generate
```

The `generate` target rebuilds the op table, the TypeScript SDK and the
reference docs. Regenerate before building when an op schema changes.

## Tests

| Area | File |
|---|---|
| JSON, runtime, IPC, policy | `runtime/tests/test_json.cpp`, `test_runtime.cpp`, `test_policy.cpp` |
| Standard modules | `runtime/tests/test_modules.cpp` |
| Fake PAL | `runtime/tests/fake_pal.cpp`, `fake_pal.h`, `fake_pal_modules.cpp` |
| macOS PAL | `runtime/tests/test_pal_cocoa.mm` |
| CLI | `runtime/tests/cli/` |
| Fuzz targets | `runtime/fuzz/` |

## Build and test

macOS, with the two fetched dependencies already extracted:

```sh
cmake -S runtime -B build -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_SOURCE_DIR_ZSTD=<dir> \
  -DFETCHCONTENT_SOURCE_DIR_BLAKE3=<dir>
cmake --build build -j 8
ctest --test-dir build --output-on-failure
```

Without the two `FETCHCONTENT_SOURCE_DIR` variables CMake downloads pinned
archives at configure time. Run the focused tests first (`ctest -R ...`), then
the full suite before handing a phase back.

Docs checks before a release or PR:

```sh
scripts/check-public-content.sh
python3 scripts/check-links.py
npx --yes markdownlint-cli2 "**/*.md"
```
