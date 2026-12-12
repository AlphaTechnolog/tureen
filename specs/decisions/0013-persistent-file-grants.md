# 0013. Persistent file grants

- Status: **Proposed** (2026-12-12)
- Date: 2026-12-12

## Context

[ADR 0010](0010-module-settings-and-session-grants.md) made user picks
in-memory grants that end with the window. A video editor stores media paths
in a project file; after a restart it must reopen those files without asking
the user to pick every one again. A file dropped on the window is also a
user action, but today a drop grants nothing and paths outside the static fs
scope are withheld.

The security model already says deny rules win and that a grant is a
capability with allow rules only. Any persisted grant store becomes part of
the app's security boundary: a page that can rewrite it can grant itself
access to any file.

## Options considered

1. **Persist the Tauri `persisted-scope` file.** It stores runtime scope
   changes as JSON. Compatibility is useful, but its format and trust model
   were designed for Tauri's scope engine, not Tureen's deny-wins policy.
2. **Let the app widen its own `tureen.json` fs scope.** This is simple and
   loses the user-consent boundary; a compromised page could request any
   path.
3. **A runtime-owned grant store.** The runtime writes and reads an
   append-only list of user picks, keyed by app and window label, outside
   the page's fs scope. The policy engine turns each entry into an
   allow-only capability, exactly like a session grant.
4. **A full filesystem permission system** (read/write/execute bits, ACLs,
   security-scoped bookmarks). This is a larger product with its own review.

## Decision

1. **Opt-in persistence.** `dialog.open` and `dialog.save` take
   `persist: true` (default false). A persisted pick is a user grant that
   survives restarts. `dragdrop.enable` takes
   `grant: "none" | "session" | "persistent"` (default none); a drop with a
   grant mode adds the grant before the drop event is emitted.
2. **Runtime-owned store.** Grants live in a runtime-private file under the
   app's data directory, mode 0600, written atomically. The runtime adds a
   reserved-path denial so no page can read or write that file through
   `fs`, even when its scope is `$APPDATA/**`.
3. **Shape.** Each entry has `path`, `access` (`fs:read` or `fs:write`),
   `recursive`, `addedAt` and a stable id. The file is capped at 1024
   entries. A malformed, oversized or duplicate entry is ignored with a log
   line; it is not trusted.
4. **Binding.** The store is keyed by app id and the manifest window label.
   Persisted grants are applied only to windows created from `windows[]`,
   never to a window created later through `window.create` with the same
   label. A dynamic window gets session grants only. This prevents a page
   with `window:create` from claiming a label to inherit a persisted grant.
5. **Use-time checks.** Resolve symlinks again when a grant is used. Deny
   rules still win. Revoking a grant deletes the persisted entry and
   rebuilds the policy immediately.
6. **Startup order.** Load the file before the first window is created, so
   the first page load sees the same scope it would after a reload.
7. **Fuzzing.** Add a libFuzzer target for the grants file parser and a
   negative test for a file the page tries to replace.

## Consequences

- An app must ask for `persist: true`; silent widening is impossible.
- A project can reopen its media after a restart, and a Finder drop is no
  longer silently withheld.
- The grants file is sensitive data: it reveals file paths. It is local,
  mode 0600 and never served to the page.
- The runtime owns revocation and validation; the app cannot repair a
  tampered file by editing it.
- The store is app-global, not project-global. A user who opens a project
  from another account or machine still re-picks the media.
- This supersedes the "persistent grants are deferred" sentence in
  ADR 0010. The rest of ADR 0010 stands.
