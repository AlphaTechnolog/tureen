# 0017. Native surface presentation

- Status: **Proposed**
- Date: 2026-12-15

## Context

Tureen apps render in a single system WebView. Some media and editor apps
need to show frames produced by a native renderer inside a DOM-sized region
while DOM chrome and input stay in the WebView. The current PAL has only
windows, WebViews, messages, schemes, snapshots and standard-module services;
it has no surface, texture or view-embedding API. A video editor can first
use WebGL2 and WebCodecs inside the WebView; a native surface is a later
option if that baseline misses measured performance or pixel-fidelity goals,
or if preview and export need one native renderer.

A sidecar-first native extensions design is in flight and defines a shared
operation model and a binary data plane. It explicitly leaves native
surfaces and GPU frame handoff as a separate item. The plugin C ABI v1 is
frozen and has no plugin loader yet.

The full design, platform matrix, API sketch and phased plan are in
[NATIVE_SURFACES](../core/NATIVE_SURFACES.md).

## Options considered

1. **Built-in optional `surface` module.** The runtime owns a native layer in
   each window through a new PAL surface interface; the page controls only
   rectangle, clipping, visibility and lifecycle through ordinary registry
   operations. Trusted native producers supply frames separately.
2. **In-process native plugin owns the GPU layer.** Zero-copy and flexible,
   but needs a plugin loader, platform UI types in the C ABI, a new ABI
   version and careful lifecycle enforcement; a crash takes the app down.
3. **Sidecar media engine supplies frames.** Good crash isolation and
   language choice, but a sidecar cannot own a Tureen window view; it sends
   frames to the runtime (CPU/shared memory or a future OS handle channel).
4. **WebGL2 and WebCodecs in the WebView only.** No native API risk and full
   DOM integration, but system-WebView variance and no shared native
   renderer or zero-copy path.

## Decision

1. **Add an optional built-in `surface` module** for desktop targets when
   implemented. The runtime owns the native view/layer and presentation
   through a new PAL contract; the page uses `surface.*` operations under
   explicit `surface:read`/`surface:control` permissions and window scopes.
2. **Fixed stacking invariant:** surfaces always sit above the window
   background and below the window's single WebView document layer. DOM
   content, overlays and input stay above every surface; surfaces are
   click-through because the WebView receives all input. The page leaves a
   transparent hole over the surface rectangle. WebView transparency using
   platform-supported APIs is a hard gate per platform.
3. **Separate plane boundaries.** The JSON control plane configures
   geometry and lifecycle. A native frame data plane carries trusted frames
   to the runtime's frame sink. Presentation is owned by the PAL. Page
   JavaScript never supplies OS handles, pointers or pixels.
4. **Sidecar and plugin producers integrate through existing/future
   extension mechanisms.** Sidecars cannot own windows and feed the runtime
   through the sidecar binary data plane (CPU frames first; OS handle
   transport only if that design adds one). In-process plugin drawables or
   GPU handle import use an additive future plugin ABI v2 or a trusted
   channel; **ABI v1 stays frozen**.
5. **WebGL2 + WebCodecs remains the baseline.** Native surfaces are opt-in,
   live in an optional module/profile (`opt`/`full`), and return
   `E_UNSUPPORTED` on unsupported platforms, builds or backends.
6. **Phased delivery gated by spikes:** S0 platform spikes (macOS first,
   Linux second, Windows gated on hosting mode), S1 macOS minimum slice,
   S2 Linux/Windows parity, S3 producer integration and benchmarks, S4
   optional GPU paths and mobile. Nothing is implemented by this ADR.

## Consequences

- Tureen gains a reusable presentation capability for editor/media apps
  without changing the prebuilt-runtime, app-as-data, capability or
  single-WebView model.
- Transparency, z-order and input behavior become platform-sensitive work:
  macOS public transparency, WebKitGTK RGBA/compositor behavior and Windows
  WebView2 hosting are the largest risks and each needs a spike before
  commitment.
- Surfaces are outside the DOM: apps need a DOM placeholder for layout,
  input and accessibility; snapshots need surface metadata and screenshots
  must either composite surfaces or report incompleteness.
- Sidecar zero-copy is not available until a handle transport exists; CPU
  frame copies have real bandwidth costs at 4K60.
- Adding the module grows optional runtime profiles and requires system
  graphics framework links; release optional-profile distribution is not
  implemented yet.
- Product scope must be confirmed: [PRODUCT](../product/PRODUCT.md) lists
  games and heavy custom native code as non-targets, while this is a
  bounded presentation API.

## Evidence

- Source survey of the PAL, all platform backends, IPC, module registry,
  policy, manifest, plugin ABI and dev/test tooling:
  [NATIVE_SURFACES](../core/NATIVE_SURFACES.md#2-platform-feasibility)
  (**VERIFIED (source)** on 2026-12-15).
- Primary platform documentation for WebKitGTK background color, WebView2
  hosting modes and `DefaultBackgroundColor`, DirectComposition, Apple
  `CAMetalLayer`/`IOSurface`/`underPageBackgroundColor`, DXGI shared
  handles, dma-buf, GTK overlay/GLArea and Android TextureView/SurfaceView;
  sources listed in [RESEARCH_SOURCES](../research/RESEARCH_SOURCES.md#native-surfaces-and-gpu-sharing)
  (**VERIFIED (doc)**; platform behavior in Tureen is **UNVERIFIED** until
  spikes).
- No performance or feasibility claim about Tureen's implementation is
  made before the S0 spikes and benchmarks.
