# Package an app on Linux

Use a distribution-enabled Linux CLI with the public key for your signed
runtime origin pinned at build time. You need a release runtime matching
the version, target and profile; the dev binary is not a substitute.
From the project root, set `TUREEN_RELEASE_ORIGIN` to your signed origin
directory or HTTPS URL, then run:

```sh
tureen runtime fetch --flavor release --target linux-x64 --profile minimal
tureen build --offline --target linux-x64 --profile minimal
```

Use `minimal` for core operations, `standard` for the standard modules
and `full` when optional modules are needed. Fetch and build the same
profile. Keep `tureen.lock` with the project so later builds can use the
locked runtime. Offline mode requires the verified runtime in the store;
it does not restrict network access by your frontend build command.

The CLI runs `frontend.buildCommand` if configured (use `--skip-frontend`
only if assets are ready), packs `frontend.dist` or `frontend.root`, then
places the pack next to the release executable. The default output directory
is `release/`. Extract the Linux archive and launch the executable
alongside its matching `.tpak`.

Linux output is a tar.gz; the other layouts are a Windows zip and a
zipped macOS app. Native execution of those layouts is **UNVERIFIED**
in the [packaging results](../../runtime/RESULTS.md#phase-5). Signing the
runtime manifest is distinct from OS package signing.
Maintainers producing the signed runtime origin follow
[releasing](releasing.md).

## Bundle executables and resources

Declare files that travel with the app in `tureen.json`:

```json
"bundle": {
  "externalBin": ["bin/ffmpeg", "bin/ffprobe"],
  "resources": ["assets", "licenses/third-party.txt"],
  "icon": "icons/icon.icns",
  "copyright": "Copyright 2026 Example",
  "macos": { "minimumSystemVersion": "13.0", "category": "public.app-category.video" }
}
```

`externalBin` lists executable files. `tureen build` copies each next to the
staged executable, which is `Contents/MacOS` inside a macOS app, and sets mode
`0755`. `resources` lists files or directories; they keep their
project-relative path under `Contents/Resources` on macOS and under the app
root on Linux and Windows. On macOS the build also copies `icon` into
`Contents/Resources` and writes `CFBundleIconFile`, `CFBundleDisplayName`,
`LSMinimumSystemVersion` (default `11.0`), `LSApplicationCategoryType` and
`NSHumanReadableCopyright` into `Info.plist`.

Every path is relative to the project, cannot contain `..`, and must exist
when you build. The build fails with `E_BUNDLE` for a missing path or a
symbolic link that leaves the project. `tureen doctor` reports missing paths
and external binaries without the executable bit (except on Windows, which has
no mode bits). `tureen build --json` reports the staged entries under
`bundle`.

At runtime, `path.executableDir` and the `$EXEDIR` scope variable name the
executable's directory. `$RESOURCE` and `path.resourceDir` name the resource
directory: `Contents/Resources` inside a macOS app bundle, the executable's
directory elsewhere.
