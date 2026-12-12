// @module @tauri-apps/plugin-opener
// @map openUrl mapped shell:open Same call; the URL must match capabilities[].scopes.shell.
// @map openPath mapped shell:open Opens an existing file or folder in the fs:read scope; openWith is ignored because shell.open never starts a program.
// @map revealItemInDir mapped shell:reveal One call per path, in the fs:read scope. Linux opens the containing folder when the file manager implements no reveal interface.
import { shell } from "@tureen/api";

export async function openUrl(url: string | URL, _openWith?: string): Promise<void> {
  if (_openWith) console.warn("[tureen-shim] openUrl: openWith is ignored");
  await shell.open({ url: String(url) });
}

export async function openPath(path: string, _openWith?: string): Promise<void> {
  if (_openWith) console.warn("[tureen-shim] openPath: openWith is ignored; shell.open never starts a program");
  await shell.open({ path });
}

export async function revealItemInDir(path: string | string[]): Promise<void> {
  const paths = Array.isArray(path) ? path : [path];
  if (paths.length === 0) throw new TypeError("revealItemInDir: expected at least one path");
  for (const item of paths) await shell.reveal({ path: item });
}
