# 0014. Bundled executables and user program overrides

- Status: **Proposed** (2026-12-12)
- Date: 2026-12-12

## Context

A packaged app cannot assume Homebrew or a login-shell `PATH`. Tauri
sidecars solve this with `bundle.externalBin`: the executable travels next
to the app and is launched with a scoped command. Tureen's process module
currently accepts one absolute program path or a bare `PATH` name, and the
build stages only the runtime, asset pack and notices.

The video editor also lets the user pick an `ffmpeg` binary in Settings.
Dropping that feature is a parity regression. Accepting a free-form program
path from the page would turn the process module into a generic shell and
defeat the declared-command model.

## Options considered

1. **Only bundled and `PATH` programs.** Simple and safe; loses the user
   setting.
2. **Free-form program path from the page.** Flexible; a compromised page
   can run any binary, and the argv validator no longer describes what runs.
3. **Copy the user's pick into a fixed candidate path.** The app copies the
   binary to `$APPDATA/bin/ffmpeg`; the manifest lists that path first.
   No new runtime API, but the page's own `fs:write` can replace the file
   and the runtime cannot tell a user pick from a page write.
4. **A runtime-owned override store with an explicit permission.** The page
   asks the user for a binary, then calls a configure op. The runtime
   validates and stores the path outside the page's fs scope.
5. **Code-signing or hashing every override.** Strongest, but a user's
   Homebrew or custom build will not match a pinned hash, and the app would
   have to manage keys.

## Decision

1. **Candidate lists.** A process command's `program` may be a string or an
   array. Each candidate is an absolute path after `$EXEDIR`, `$RESOURCE`
   or `$APPDATA` expansion, or a bare name resolved in `PATH`. The first
   existing executable wins. Builds put the bundled candidate first; dev
   falls back to `PATH`.
2. **Bundle manifest.** `bundle.externalBin` contains project-relative
   executables, copied next to the staged executable with the same
   basename. `bundle.resources` copies project-relative files or
   directories under the resource directory. `bundle.icon`,
   `bundle.copyright`, `bundle.macos.minimumSystemVersion` and
   `bundle.macos.category` populate the macOS bundle metadata.
3. **Opt-in override.** A command opts in with `"allowOverride": true`.
   `process.setProgramOverride({ command, path })` and
   `process.clearProgramOverride({ command })` need `process:configure`.
   The path must be absolute, a regular file, executable and in the
   calling window's `fs:read` scope. A dialog pick creates that grant; this
   keeps a page with `process:configure` from naming an executable the user
   never picked.
4. **Runtime-owned store.** Overrides live in a runtime-private file, mode
   0600, outside the page's fs scope. The runtime denies page access to the
   file. A missing or non-executable override is ignored and logged; the
   manifest candidates remain the fallback.
5. **Audit.** Setting or clearing an override writes an `info` log record
   with the command name and the path. The user's file dialog is the
   consent; the page cannot call the op without the permission.
6. **No free-form argv.** The override changes only the program, never the
   argument template. Every argument is still validated by the declared
   enum, regex or path rule.

## Consequences

- A distributed app is self-contained; a Finder launch never depends on a
  login shell.
- A user can keep a custom ffmpeg, but the runtime records and validates it.
- A compromised page with `process:configure` could point a declared
  command at a different executable. Apps that do not need the setting
  omit `allowOverride`; the permission is not in the default capability.
- The override is app-global. A project cannot carry a per-project binary.
- The `program` array is a public manifest shape; changing it later breaks
  apps.
