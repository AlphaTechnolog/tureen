# 0015. Local-file asset protocol

- Status: **Proposed** (2026-12-12)
- Date: 2026-12-12

## Context

Tauri's `convertFileSrc` returns an `asset://` URL that the WebView can
load with HTTP Range support. Tureen today serves packed assets from
`tureen://app` and exposes an IPC byte channel, but has no scoped local-file
route. The shim's `loadFileSrc` reads a whole file with `fs.readFile` and
returns a blob URL. A 10-minute video must not be loaded into memory to
seek it.

The WebView is the system WebView. On macOS, a custom scheme request is a
`WKURLSchemeTask`; its request headers are available, which is the missing
piece for `Range`. On GTK and Windows the platform request object exposes
headers, but the exact API differs.

## Options considered

1. **Blob URLs only.** Keeps the current code; cannot seek a large file
   without reading it, and the 256 MiB `fs.readFile` cap applies.
2. **A local HTTP server.** Familiar Range implementation; opens a
   listener, conflicts with the architecture and adds a local attack
   surface.
3. **A route on the existing app scheme.** Same origin as the page, no
   listener, reuses the scheme handler and the fs scope. The URL shape is
   new and public.
4. **A separate `tureen-asset://` scheme.** Cleaner separation; another
   scheme registration and CSP entry, and a second authorization path.

## Decision

1. **Route on the app scheme.**
   `tureen://app/__tureen/file?path=<percent-encoded absolute path>` is the
   only local-file URL. The runtime resolves the path, requires `fs:read`
   for the calling window, rejects directories and non-regular files, and
   opens without following a swapped symlink.
2. **GET and HEAD.** Support `Range: bytes=start-end`, `bytes=start-` and
   `bytes=-suffix`. Return `206` with `Content-Range`, `Content-Length`
   and `Accept-Ranges: bytes`; `416` with `Content-Range: bytes */<size>`
   for an unsatisfiable range; `200` with `Accept-Ranges` otherwise.
   MIME comes from the extension; unknown types are
   `application/octet-stream`.
3. **Headers from the PAL.** Add
   `tureen_pal_scheme_header(request, name)` to `pal.h`. macOS reads
   `WKURLSchemeTask.request.allHTTPHeaderFields`; GTK and Windows read the
   platform request headers. A platform that cannot expose headers returns
   null and the range test is skipped there.
4. **SDK helper.** `assetUrl(path)` is a hand-written synchronous helper in
   `sdk/api/src/core.ts`. It formats the URL only; authorization stays in
   the scheme handler. The Tauri shim maps `convertFileSrc` to it and makes
   `loadFileSrc` an alias. The browser fallback remains a blob.
5. **CSP.** The default CSP keeps `media-src 'self'` and `img-src 'self'`
   (plus `blob:`), so the route works without a custom CSP. An app that
   supplies its own CSP must keep `'self'` for those directives.
6. **Dev origin.** A page served from `http://127.0.0.1:<port>` may load a
   `tureen://` subresource or may not, depending on the WebView. Test it
   before building a fallback. Any fallback is dev-only: either a loopback
   listener with a random port and a per-session token, or a Vite middleware
   backed by the CLI control socket. Production opens no listener.
7. **Bounded responses.** A rangeless response above 16 MiB is refused with
   `416`. Any single `206` body is also capped at 16 MiB; `Content-Range`
   and `Content-Length` name the slice that is sent, and the client asks for
   the next slice.

## Consequences

- Preview seek works without loading the file; the same route serves
  thumbnails and cached text PNGs.
- The route is same-origin with the page, so a page script can fetch any
  file in its fs scope. That is the same authority `fs.readFile` already
  gives it.
- The URL shape and the PAL header function are public; changing them
  breaks apps and shims.
- The asset protocol is not a new permission. It is `fs:read` plus the
  existing scope engine, which keeps one authorization path.
- Windows and GTK need their own header and file-serving checks; a missing
  implementation returns `E_UNSUPPORTED`, not an unscoped response.
