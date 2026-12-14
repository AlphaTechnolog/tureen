// Shared between the Cocoa PAL files (pal_cocoa.mm, pal_cocoa_modules.mm).
#pragma once
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

#include <functional>
#include <set>

#include "tureen/pal.h"

@class TureenDelegate;

// The draggable strip at the top of the window and enough of it to grab.
// `preventOverflow` only moves a frame when fewer than these remain visible;
// native tests use the same values for the reachability assertions.
inline constexpr CGFloat kTureenTitlebarStrip = 28;
inline constexpr CGFloat kTureenMinVisibleTitlebar = 80;

// The WebView of every window: file drops reach the runtime through it
// when the dragdrop module enabled them (pal_cocoa_modules.mm).
@interface TureenWebView : WKWebView
@property(nonatomic, assign) tureen_window *tureenWindow;
@end

struct tureen_window {
  NSWindow *win = nil;
  TureenWebView *view = nil;
  TureenDelegate *delegate = nil;
  bool closing = false;
  void (*initial_load)(int) = nullptr;  // update trial: first page load result
  int main_status = 0;                  // HTTP status of the last main-frame response
  bool prevent_overflow = false;        // keep the titlebar reachable
  bool fixing_frame = false;            // a clamp is in flight; ignore its move
  // P5c: custom traffic-light position; re-applied after a title change,
  // a resize and after leaving native fullscreen, where AppKit resets the
  // frames. The native button y is captured before the first inset so a
  // re-apply can reproduce tao's layout from the same values.
  bool has_traffic_light_position = false;
  int traffic_light_x = 0, traffic_light_y = 0;
  bool traffic_light_defaults_valid = false;
  CGFloat traffic_light_default_button_y = 0;
  // A native window-server drag is in flight: windowDidMove: must not clamp
  // the frame, because changing it ends the drag and snaps the window back.
  // performWindowDragWithEvent: returns immediately and may never deliver a
  // mouseUp, so drag_timer polls the pressed button until the gesture ends.
  bool dragging = false;
  NSTimer *drag_timer = nil;
  NSUInteger drag_button_mask = 1;
  std::set<tureen_reply *> replies;
  std::set<tureen_scheme_request *> requests;
  // Pending dialogs and popups: called when the window goes, they finish
  // with an error and remove themselves.
  std::set<std::function<void()> *> pending;
  NSMenu *menu = nil;  // menu module: the menu bar while this window is key
  NSMenu *services = nil;  // the Services submenu of this window's app menu
  bool drop_enabled = false;
};

bool tureen_cocoa_known(tureen_window *w);
// The window is closing: fails its pending dialogs and menus.
void tureen_cocoa_window_closing(tureen_window *w);
// The window became key: its menu bar becomes the application's main menu.
void tureen_cocoa_window_key(tureen_window *w);
// Test hook: suppress the NSWorkspace launch in shell.open and shell.reveal
// so a test can check the path guards without leaving Finder windows. The
// release runtime leaves this enabled.
void tureen_cocoa_set_shell_open_enabled(int enabled);
// Test hooks for a native drag: performWindowDragWithEvent: needs a trusted
// mouse-down, so tests check the state around the call instead. begin
// restores a zoomed window and marks the drag in flight; start also arms the
// release watcher as the real call does; end clears the state and applies
// preventOverflow again.
void tureen_cocoa_begin_window_drag(tureen_window *w);
void tureen_cocoa_start_window_drag(tureen_window *w, NSUInteger button_mask);
void tureen_cocoa_end_window_drag(tureen_window *w);
