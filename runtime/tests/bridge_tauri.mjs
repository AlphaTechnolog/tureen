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

function load(label, dom) {
  const window = {
    tureenAndroid: {
      addEventListener() {},
      postMessage(text) {
        if (dom) dom.messages.push(text);
      },
    },
  };
  const document = dom ? dom.document : { addEventListener() {} };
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
    Element: dom ? dom.Element : class {},
  };
  if (label !== undefined) sandbox.__tureen_label = label;
  vm.createContext(sandbox);
  vm.runInContext(source, sandbox, { filename: "bridge.js" });
  return window;
}

// Just enough DOM for the drag-region handler: a target whose closest()
// answers the two selectors the bridge uses, and an event that records the
// default-action calls.
function dragDom() {
  const messages = [];
  const listeners = [];
  class Element {
    constructor(attrs = {}, parent = null, interactive = false) {
      this.attrs = attrs;
      this.parent = parent;
      this.interactive = interactive;
    }
    closest(selector) {
      let node = this;
      if (selector === "[data-tauri-drag-region]") {
        while (node) {
          if (Object.prototype.hasOwnProperty.call(node.attrs, "data-tauri-drag-region")) return node;
          node = node.parent;
        }
        return null;
      }
      while (node) {
        if (node.interactive) return node;
        node = node.parent;
      }
      return null;
    }
    getAttribute(name) {
      return Object.prototype.hasOwnProperty.call(this.attrs, name) ? this.attrs[name] : null;
    }
    contains(node) {
      while (node) {
        if (node === this) return true;
        node = node.parent;
      }
      return false;
    }
  }
  const document = {
    addEventListener(type, fn) {
      if (type === "mousedown") listeners.push(fn);
    },
  };
  return { Element, document, listeners, messages };
}

function mousedown(dom, target, extra = {}) {
  const event = {
    button: 0,
    defaultPrevented: false,
    target,
    prevented: false,
    stopped: false,
    preventDefault() {
      this.prevented = true;
    },
    stopImmediatePropagation() {
      this.stopped = true;
    },
    ...extra,
  };
  for (const fn of dom.listeners) fn(event);
  return event;
}

function dragging(dom) {
  return dom.messages.some((text) => text.includes("window.startDragging"));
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

test("drag region: a mousedown starts a drag and cancels the default action", () => {
  const dom = dragDom();
  load("main", dom);
  const region = new dom.Element({ "data-tauri-drag-region": "" });
  const label = new dom.Element({}, region);
  const event = mousedown(dom, label);
  assert.equal(event.prevented, true);   // no text selection
  assert.equal(event.stopped, true);     // no other document listener
  assert.equal(dragging(dom), true);
});

test("drag region: data-tauri-drag-region=\"false\" disables the region", () => {
  const dom = dragDom();
  load("main", dom);
  const region = new dom.Element({ "data-tauri-drag-region": "false" });
  const label = new dom.Element({}, region);
  const event = mousedown(dom, label);
  assert.equal(event.prevented, false);
  assert.equal(event.stopped, false);
  assert.equal(dragging(dom), false);
});

test("drag region: buttons and other interactive controls keep their behavior", () => {
  const dom = dragDom();
  load("main", dom);
  const region = new dom.Element({ "data-tauri-drag-region": "deep" });
  const button = new dom.Element({}, region, true);
  const event = mousedown(dom, button);
  assert.equal(event.prevented, false);
  assert.equal(dragging(dom), false);
});

test("drag region: an already handled or non-primary mousedown is ignored", () => {
  const dom = dragDom();
  load("main", dom);
  const region = new dom.Element({ "data-tauri-drag-region": "" });
  const label = new dom.Element({}, region);
  assert.equal(mousedown(dom, label, { defaultPrevented: true }).prevented, false);
  assert.equal(mousedown(dom, label, { button: 2 }).prevented, false);
  assert.equal(dragging(dom), false);
});
