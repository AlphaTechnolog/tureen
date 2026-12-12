// Test fixture written for the Tureen migration tests (MIT).
import { invoke } from "@tauri-apps/api/core";
import { emit } from "@tauri-apps/api/event";
import { openPath, revealItemInDir } from "@tauri-apps/plugin-opener";
import { restoreStateCurrent, saveWindowState } from "@tauri-apps/plugin-window-state";
import { check } from "@tauri-apps/plugin-updater";

export async function boot(): Promise<void> {
  await invoke("render", { input: "clip" });
  await openPath("/tmp/notes");
  await revealItemInDir("/tmp/notes");
  await restoreStateCurrent();
  await saveWindowState();
  await check();
  await emit("ready");
}
