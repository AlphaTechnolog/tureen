// assetUrl() chooses the dev loopback URL when the dev runtime injected the
// asset globals, and the app origin otherwise. Node 24 runs the TypeScript
// source directly with type stripping, so this tests the real SDK helper.
import { test } from "node:test";
import assert from "node:assert/strict";

import { assetUrl } from "../../sdk/api/src/core.ts";

const g = globalThis;

function reset() {
  delete g.location;
  delete g.__TUREEN_DEV_ASSET_ORIGIN;
  delete g.__TUREEN_DEV_ASSET_TOKEN;
}

test("production uses the app scheme", () => {
  reset();
  assert.equal(assetUrl("/tmp/a b.mp4"), "tureen://app/__tureen/file?path=%2Ftmp%2Fa%20b.mp4");
  assert.equal(assetUrl("/tmp/plain.txt"), "tureen://app/__tureen/file?path=%2Ftmp%2Fplain.txt");
});

test("Windows production uses the app origin", () => {
  reset();
  g.location = { protocol: "https:", host: "tureen.localhost", hostname: "tureen.localhost" };
  assert.equal(assetUrl("/tmp/a.mp4"), "https://tureen.localhost/__tureen/file?path=%2Ftmp%2Fa.mp4");
});

test("dev uses the loopback origin and token", () => {
  reset();
  g.location = { protocol: "http:", host: "127.0.0.1:5173", hostname: "127.0.0.1" };
  g.__TUREEN_DEV_ASSET_ORIGIN = "http://127.0.0.1:60421";
  g.__TUREEN_DEV_ASSET_TOKEN = "0123456789abcdef0123456789abcdef";
  assert.equal(
    assetUrl("/tmp/a b.mp4"),
    "http://127.0.0.1:60421/0123456789abcdef0123456789abcdef/__tureen/file?path=%2Ftmp%2Fa%20b.mp4",
  );
});

test("a trailing slash on the injected origin is not doubled", () => {
  reset();
  g.__TUREEN_DEV_ASSET_ORIGIN = "http://127.0.0.1:60421/";
  g.__TUREEN_DEV_ASSET_TOKEN = "0123456789abcdef0123456789abcdef";
  assert.equal(
    assetUrl("/x"),
    "http://127.0.0.1:60421/0123456789abcdef0123456789abcdef/__tureen/file?path=%2Fx",
  );
});

test("a partial dev injection falls back to the app origin", () => {
  reset();
  g.__TUREEN_DEV_ASSET_ORIGIN = "http://127.0.0.1:60421";
  assert.equal(assetUrl("/x"), "tureen://app/__tureen/file?path=%2Fx");
  delete g.__TUREEN_DEV_ASSET_ORIGIN;
  g.__TUREEN_DEV_ASSET_TOKEN = "0123456789abcdef0123456789abcdef";
  assert.equal(assetUrl("/x"), "tureen://app/__tureen/file?path=%2Fx");
});

test("empty paths are rejected", () => {
  reset();
  assert.throws(() => assetUrl(""), TypeError);
});
