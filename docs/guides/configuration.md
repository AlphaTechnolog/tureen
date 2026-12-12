# Configure tureen.json

Put the manifest at the project root. The parser accepts JSON with
`//` and `/* ... */` comments, not duplicate keys. This configuration
expects a file at `web/index.html`:

```json
{
  "app": { "id": "com.example.notes", "name": "Notes", "version": "0.1.0" },
  "windows": [{ "label": "main", "title": "Notes" }],
  "frontend": { "root": "web" },
  "capabilities": [{ "id": "info", "windows": ["main"], "permissions": ["app:read"] }]
}
```

| Field | Type and meaning |
|---|---|
| `app.id` | String up to 128 bytes. At least two dot-separated segments; each starts with a letter and contains letters, digits or hyphens. Default: `dev.tureen.app`. |
| `app.name`, `app.version` | Nonempty strings (up to 1024 and 64 bytes). Defaults: `Tureen app`, `0.0.0`. |
| `windows` | Array. Each window requires a unique `label` (1–64 letters, digits, underscores or hyphens). Optional `title` and app-local `url`; URL defaults to `/index.html`. Integer `width` and `height` range from 100 to 16384 and default to 800 and 600. |
| `frontend.root`, `frontend.dist` | Static source directory (default: `.`) and packaged assets directory (default: root). Use project-relative paths without parent segments. |
| `frontend.devServer` | One of `auto` (default), `vite` or `none`. Use `none` for static files. |
| `frontend.devUrl` | URL for a server you run: HTTP on a loopback host with an explicit port. |
| `frontend.buildCommand` | Single-line command executed before packing; unset by default. Review it before building an unfamiliar project. |
| `capabilities` | Array; each entry requires a unique `id` and a nonempty `windows` list. Optional `description`, `origins`, `platforms`, `permissions`, `deny` and `scopes`. See [security](security.md). |
| `security.csp` | Nonempty single-line Content Security Policy string (up to 8192 bytes). |
| `modules` | Settings, not grants: `process.commands`, `deeplink.schemes`, `deeplink.singleInstance`, `updater.endpoint` and `updater.pubkeys`. See [module examples](modules.md). |
| `bundle.externalBin` | Array of at most 256 project-relative executable files. `tureen build` copies each next to the staged executable (`Contents/MacOS` in a macOS app) with mode `0755`. |
| `bundle.resources` | Array of at most 256 project-relative files or directories. The build copies them under `Contents/Resources` on macOS and under the app root on Linux and Windows, keeping the relative path. |
| `bundle.icon`, `bundle.copyright` | A project-relative `.icns` file and a single-line copyright string. The build copies the icon into `Contents/Resources` and writes `CFBundleIconFile` and `NSHumanReadableCopyright`. |
| `bundle.macos` | `minimumSystemVersion` (`LSMinimumSystemVersion`, a dotted version, default `11.0`) and `category` (`LSApplicationCategoryType`, for example `public.app-category.video`). |
| `$schema`, `plugins` | The parser accepts a string for `$schema` and an object for `plugins`. Acceptance does not load a plugin. |

Bundle paths are relative to the project, cannot contain `..`, and must name
an existing file or directory when you build. `tureen doctor` reports missing
paths and external binaries without the executable bit.

Unknown top-level keys are errors. The parser and defaults are in
`runtime/src/core/manifest.cpp` and `manifest.h`. Use `tureen doctor`
inside the project to diagnose a manifest error.
