# 0016. Cancellable window close

- Status: **Proposed** (2026-12-12)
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
4. **PAL.** The close callback returns whether the window may close, or a
   new `window_should_close` callback is added. macOS uses
   `windowShouldClose:`, GTK the delete-event, Windows `WM_CLOSE`.
5. **Quit.** `tureen_pal_quit` closes windows through the same gate. If
   any window refuses, quit is cancelled. Closing the last window still
   ends the app through the existing last-window path.
6. **Cleanup.** The runtime tears down calls, streams, grants, process
   handles and window state only after the close is allowed or forced.

## Consequences

- The app owns the save/discard/cancel prompt and the save flow.
- A page can hold a window open indefinitely. This is the same trade-off
  as Tauri and is documented; force quit remains available.
- The close path now has a second state (pending). Tests must cover a
  second request, a force close during a prompt, app quit with several
  windows, and a window closed while a render runs.
- The op and event names are public; changing them breaks apps.
