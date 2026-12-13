// Tauri feature detection in the page bridge: __TAURI_INTERNALS__ exists with
// the metadata, callback and invoke boundary; __TAURI__ never does.
import { test } from "node:test";
import assert from "node:assert/strict";
import fs from "node:fs";
import vm from "node:vm";
import path from "node:path";
import { fileURLToPath } from "node:url";

const source = fs.readFileSync(
  path.join(path.dirname(fileURLToPath(import.meta.url)), "../src/js/bridge.js"),
  "utf8",
);

function load(label) {
  const window = { tureenAndroid: { addEventListener() {}, postMessage() {} } };
  const document = { addEventListener() {} };
  const sandbox = {
    window,
    document,
    console,
    setTimeout,
    Map,
    Number,
    Object,
    Promise,
    JSON,
    String,
    Array,
    TypeError,
  };
  if (label !== undefined) sandbox.__tureen_label = label;
  vm.createContext(sandbox);
  vm.runInContext(source, sandbox, { filename: "bridge.js" });
  return window;
}

test("detection: __TAURI_INTERNALS__ exists, __TAURI__ does not", () => {
  const window = load("main");
  assert.equal(typeof window.__tureen, "object");
  assert.equal(typeof window.__TAURI_INTERNALS__, "object");
  assert.equal(window.__TAURI__, undefined);
  // What a Tauri v2 app's isTauri() checks.
  assert.equal("__TAURI_INTERNALS__" in window, true);
});

test("metadata carries the injected window label", () => {
  const window = load("editor-2");
  assert.equal(window.__TAURI_INTERNALS__.metadata.currentWindow.label, "editor-2");
  assert.equal(window.__TAURI_INTERNALS__.metadata.currentWebview.label, "editor-2");
  assert.equal(load().__TAURI_INTERNALS__.metadata.currentWindow.label, "");
});

test("transformCallback registers callbacks and once removes them", () => {
  const internals = load("main").__TAURI_INTERNALS__;
  const seen = [];
  const once = internals.transformCallback((value) => seen.push(value), true);
  const many = internals.transformCallback((value) => seen.push(value), false);
  assert.equal(typeof once, "number");
  assert.notEqual(once, many);
  internals.callbacks.get(once)("a");
  assert.equal(internals.callbacks.has(once), false);  // once removed itself
  internals.callbacks.get(many)("c");
  assert.deepEqual(seen, ["a", "c"]);
  internals.unregisterCallback(many);
  assert.equal(internals.callbacks.has(many), false);
});

test("invoke rejects Tauri commands with a clear unsupported error", async () => {
  const internals = load("main").__TAURI_INTERNALS__;
  await assert.rejects(internals.invoke("plugin:event|listen", {}), (error) => {
    assert.equal(error.code, "E_UNSUPPORTED");
    assert.match(error.message, /does not execute Tauri commands/);
    return true;
  });
});
