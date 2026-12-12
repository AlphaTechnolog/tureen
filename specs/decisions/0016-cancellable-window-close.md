# 0016. Cancellable window close

- Status: **Accepted** (2026-12-12)
- Date: 2026-12-12

## Context

An editor with unsaved work must ask before closing. Tauri exposes
`onCloseRequested`, whose event can be cancelled, and `destroy()` for a
forced close. Tureen's PAL close callback is one-way: the native window is
already closing, `window.close` is final, and the window-state and process
cleanup run unconditionally. The shim's `onCloseRequested` is a logged
no-op.

The close path also reaches app quit. On macOS the app menu's Quit calls
`tureenCloseAll:`, which closes every window. If one window refuses, quit
must be cancelled rather than leaving a half-closed app.

## Options considered

1. **Page-side `beforeunload`.** No runtime change, but it is not reliable
   in a system WebView, has no native Quit integration and gives a poor
   prompt.
2. **A native confirmation dialog owned by the runtime.** Simple, but it
   cannot show the app's save/discard/cancel UI or run the app's save flow.
3. **A close-request event with an explicit answer.** The runtime asks the
   page, the page decides, and a forced close bypasses the gate. This
   matches Tauri's API and keeps the app in control.
4. **A timeout that closes a hung page.** Prevents a stuck app, but can
   lose data and makes the semantics unpredictable.

## Decision

1. **Opt-in guard.** `window.setCloseGuard({ enabled })` enables the gate
   for the calling window (`window:close`, window scope). It is off by
   default.
2. **Request event.** When the guard is on, the native close button,
   `window.close`, `Cmd+W` and app quit emit `window.close-requested` and
   keep the window open. A second request while one is pending is
   coalesced; it does not queue another event.
3. **Answer.** The page calls `window.close({ force: true })` to close or
   `window.cancelClose()` to stay. `destroy()` in the Tauri shim maps to
   the forced close. There is no timeout; a hung page leaves the window
   open and the OS force-quit still works.
4. **PAL.** A close-request callback returns whether the window may close:
   `on_close_request` in `tureen_pal_callbacks`. macOS uses
   `windowShouldClose:`, GTK the delete-event, Windows `WM_CLOSE`. A second
   callback, `on_quit_request`, answers the platform terminate path.
5. **Quit.** `Runtime::quit` and the PAL's Cmd+Q/application-terminate path
   ask every guarded window. If any refuses, the quit is cancelled and no
   window is destroyed. A forced close of the last guarded window resumes a
   cancelled quit. Closing the last window still ends the app through the
   existing last-window path.
6. **Cleanup.** The runtime tears down calls, streams, grants, process
   handles and window state only after the close is allowed or forced.

## Consequences

- The app owns the save/discard/cancel prompt and the save flow.
- A page can hold a window open indefinitely. This is the same trade-off
  as Tauri and is documented; force quit remains available.
- The close path now has a second state (pending). Tests cover a second
  request, a force close during a prompt, app quit with several windows,
  and a window closed while a render runs.
- The op and event names are public; changing them breaks apps.

## Implementation

`window.setCloseGuard`, `window.close` (`force`) and `window.cancelClose`
are in [`runtime/ops/window.json`](../../runtime/ops/window.json); the event
is `window.close-requested`. The per-window flag and the pending request
live in `WindowState` in
[`runtime.cpp`](../../runtime/src/core/runtime.cpp). The event is lossless:
the runtime does not coalesce it with the event rate limit, and a second
request while one is pending emits nothing. There is no timer. A page
reload keeps the guard but drops an unanswered request and cancels a pending
quit, because the listener lived in the old document.

The PAL gained `on_close_request` and `on_quit_request` in
[`pal.h`](../../runtime/include/tureen/pal.h). macOS implements
`windowShouldClose:` on the window delegate and `applicationShouldTerminate:`
on the application delegate; the app menu's Close item (`performClose:`,
Cmd+W) and Quit item (`terminate:`, Cmd+Q) use those paths. GTK binds
`delete-event`, Windows `WM_CLOSE`, and the fake PAL exposes
`request_close`/`request_quit` to tests. `tureen_pal_window_close` remains
the forced close; it never asks the callback. GTK and Windows have no
platform application-terminate callback in this host: their native quit
gesture is the window close request (Alt+F4, the window manager), and
`app.exit` uses the same runtime quit gate. An explicit app-quit menu item
arrives as a page event, so the app calls `app.exit`.

**VERIFIED** by [`test_modules`](../../runtime/tests/test_modules.cpp)
(permissions and window scope, default and forced close, coalescing,
cancel, disabling a guard, no timeout, in-flight work during a prompt,
quit veto/allow and resume) and [`test_pal_cocoa`](../../runtime/tests/test_pal_cocoa.mm)
(Cmd+W, close button, forced close and the terminate veto). The GTK and
Windows native close handlers are **UNVERIFIED**: this phase did not build
or run those hosts, and they use the same callback contract as the verified
backends.

The shim
([`window.ts`](../../cli/shims/tauri/src/window.ts)) enables the guard in
`onCloseRequested` (reference-counted per label), bridges the event to a
`tauri://close-requested` shape with `preventDefault()`, and force-closes
unless the handler prevents it. `destroy()` force-closes; `close()` keeps
Tauri semantics. Only the current window can register the listener, because
Tureen events are page-local.
