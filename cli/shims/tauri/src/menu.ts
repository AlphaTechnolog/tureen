// @module @tauri-apps/api/menu
// @map Menu partial menu:set setAsWindowMenu and popup map to menu.setWindowMenu and menu.popup; setAsAppMenu sends an app role menu that the runtime merges with the standard application items.
// @map MenuItem partial menu:set id, text, enabled, accelerator and action; later changes use menu.setItem.
// @map Submenu partial menu:set Nested items; later item changes use menu.setSubmenuItems.
// @map CheckMenuItem partial menu:set checked is sent when the menu is set; setChecked uses menu.setItem.
// @map PredefinedMenuItem mapped menu:set Roles are native: About, Services, Hide, HideOthers, ShowAll, Quit, CloseWindow, Minimize, Maximize, Fullscreen, Undo, Redo, Cut, Copy, Paste, SelectAll and Separator.
// @map IconMenuItem partial menu:set The icon is ignored.
// @map MenuItemOptions mapped - Type.
// @map SubmenuOptions mapped - Type.
// @map MenuOptions mapped - Type.
// @map CheckMenuItemOptions mapped - Type.
// @map PredefinedMenuItemOptions mapped - Type.
import { menu as m } from "@tureen/api";
import { warnOnce } from "./internal.js";

type Action = (id: string) => void;
type Role =
  | "about"
  | "services"
  | "hide"
  | "hideOthers"
  | "showAll"
  | "quit"
  | "close"
  | "minimize"
  | "zoom"
  | "fullscreen"
  | "undo"
  | "redo"
  | "cut"
  | "copy"
  | "paste"
  | "selectAll";
type Item = {
  id?: string;
  label: string;
  enabled?: boolean;
  checked?: boolean;
  accelerator?: string;
  role?: Role;
  items?: Item[];
};
type AppItem = Omit<Item, "role"> & { role?: Role | "app" };
const actions = new Map<string, Action>();
let listening = false;
let next = 0;
let activeMenu: Menu | null = null;

/** Runs the action of a clicked item; also used by the tray shim. */
export function dispatch(id: string): void {
  actions.get(id)?.(id);
}

function ensureListener() {
  if (listening) return;
  listening = true;
  m.onClick((e) => dispatch(e.id));
}

function notFound(e: unknown): boolean {
  return (e as { code?: unknown } | null)?.code === "E_NOT_FOUND";
}

export interface MenuItemOptions {
  id?: string;
  text: string;
  enabled?: boolean;
  accelerator?: string;
  action?: Action;
}
export interface CheckMenuItemOptions extends MenuItemOptions {
  checked?: boolean;
}
export interface IconMenuItemOptions extends MenuItemOptions {
  icon?: unknown;
}
export interface SubmenuOptions {
  id?: string;
  text: string;
  enabled?: boolean;
  items?: MenuEntry[];
}
export interface MenuOptions {
  id?: string;
  items?: MenuEntry[];
}
export interface PredefinedMenuItemOptions {
  item: string | { About: unknown };
  text?: string;
}
type MenuEntry = MenuItem | CheckMenuItem | IconMenuItem | Submenu | PredefinedMenuItem | MenuItemOptions | SubmenuOptions;

class Base {
  id: string;
  label: string;
  enabled: boolean;
  accelerator?: string;
  role?: Role;
  constructor(o: { id?: string; text?: string; enabled?: boolean; accelerator?: string; action?: Action }) {
    this.id = o.id ?? `menu-${++next}`;
    this.label = o.text ?? "";
    this.enabled = o.enabled ?? true;
    this.accelerator = o.accelerator;
    if (o.action) actions.set(this.id, o.action);
  }
  async text(): Promise<string> {
    return this.label;
  }
  async setText(text: string): Promise<void> {
    this.label = text;
    await this.update({ label: text });
  }
  async isEnabled(): Promise<boolean> {
    return this.enabled;
  }
  async setEnabled(enabled: boolean): Promise<void> {
    this.enabled = enabled;
    await this.update({ enabled });
  }
  async setAccelerator(accelerator: string | null): Promise<void> {
    this.accelerator = accelerator ?? undefined;
    if (this.role) {
      warnOnce("PredefinedMenuItem.setAccelerator", "a role keeps its native shortcut");
      return;
    }
    await this.update({ accelerator: accelerator ?? "" });
  }
  async close(): Promise<void> {
    actions.delete(this.id);
  }
  /** Applies a change to the native menu when this item belongs to the set menu. */
  protected async update(patch: { label?: string; enabled?: boolean; checked?: boolean; accelerator?: string }): Promise<void> {
    const menu = activeMenu;
    if (!menu || ((this as Base) !== (menu as Base) && !menu.contains(this))) return;
    if (this instanceof Container) {
      await this.applyMenu(menu);  // a submenu or menu property change re-sets the menu
      return;
    }
    if (this.role) {
      await this.applyMenu(menu);  // a role has no id: rebuild the menu so its label/enabled changes
      return;
    }
    try {
      await m.setItem({ id: this.id, ...patch });
    } catch (e) {
      if (!notFound(e)) throw e;
      warnOnce("menu.setItem", "the menu is not set; the change applies when it is");
    }
  }
  private async applyMenu(menu: Menu): Promise<void> {
    try {
      await menu.apply();
    } catch (e) {
      if (!notFound(e)) throw e;
      warnOnce("menu.setItem", "the menu is not set; the change applies when it is");
    }
  }
  toItem(): Item {
    return { id: this.id, label: this.label || this.id, enabled: this.enabled, ...(this.accelerator ? { accelerator: this.accelerator } : {}) };
  }
}

export class MenuItem extends Base {
  static async new(o: MenuItemOptions): Promise<MenuItem> {
    return new MenuItem(o);
  }
}
export class IconMenuItem extends Base {
  static async new(o: IconMenuItemOptions): Promise<IconMenuItem> {
    return new IconMenuItem(o);
  }
  async setIcon(): Promise<void> {
    warnOnce("IconMenuItem.setIcon", "menu icons are not implemented");
  }
}
export class CheckMenuItem extends Base {
  checked: boolean;
  constructor(o: CheckMenuItemOptions) {
    super(o);
    this.checked = o.checked ?? false;
  }
  static async new(o: CheckMenuItemOptions): Promise<CheckMenuItem> {
    return new CheckMenuItem(o);
  }
  async isChecked(): Promise<boolean> {
    return this.checked;
  }
  async setChecked(checked: boolean): Promise<void> {
    this.checked = checked;
    await this.update({ checked });
  }
  override toItem(): Item {
    return { ...super.toItem(), checked: this.checked };
  }
}

const ROLE: Record<string, Role> = {
  About: "about",
  Services: "services",
  Hide: "hide",
  HideOthers: "hideOthers",
  ShowAll: "showAll",
  Quit: "quit",
  CloseWindow: "close",
  Minimize: "minimize",
  Maximize: "zoom",
  Fullscreen: "fullscreen",
  Undo: "undo",
  Redo: "redo",
  Cut: "cut",
  Copy: "copy",
  Paste: "paste",
  SelectAll: "selectAll",
};

export class PredefinedMenuItem extends Base {
  kind: string;
  constructor(o: PredefinedMenuItemOptions) {
    const kind = typeof o.item === "string" ? o.item : "About";
    super({ text: o.text ?? kind });
    this.kind = kind;
    if (kind !== "Separator") {
      const role = ROLE[kind];
      if (role) this.role = role;
      else warnOnce(`PredefinedMenuItem ${kind}`, "unknown predefined item; shown as a plain item");
    }
  }
  static async new(o: PredefinedMenuItemOptions): Promise<PredefinedMenuItem> {
    return new PredefinedMenuItem(o);
  }
  override toItem(): Item {
    if (this.kind === "Separator") return { label: "-" };
    return { ...(this.role ? { role: this.role } : {}), label: this.label || this.kind, enabled: this.enabled };
  }
}

function entry(e: MenuEntry): Base {
  if (e instanceof Base) return e;
  return "items" in e ? new Submenu(e as SubmenuOptions) : new MenuItem(e as MenuItemOptions);
}

class Container extends Base {
  entries: Base[];
  constructor(o: { id?: string; text?: string; enabled?: boolean; items?: MenuEntry[] }) {
    super(o);
    this.entries = (o.items ?? []).map(entry);
  }
  contains(item: Base): boolean {
    for (const x of this.entries) {
      if (x === item) return true;
      if (x instanceof Container && x.contains(item)) return true;
    }
    return false;
  }
  async append(items: MenuEntry | MenuEntry[]): Promise<void> {
    this.entries.push(...(Array.isArray(items) ? items : [items]).map(entry));
    await this.commit();
  }
  async prepend(items: MenuEntry | MenuEntry[]): Promise<void> {
    this.entries.unshift(...(Array.isArray(items) ? items : [items]).map(entry));
    await this.commit();
  }
  async insert(items: MenuEntry | MenuEntry[], position: number): Promise<void> {
    this.entries.splice(position, 0, ...(Array.isArray(items) ? items : [items]).map(entry));
    await this.commit();
  }
  async remove(item: Base): Promise<void> {
    this.entries = this.entries.filter((x) => x !== item);
    await this.commit();
  }
  async removeAt(position: number): Promise<Base | null> {
    const removed = this.entries.splice(position, 1)[0] ?? null;
    if (removed) await this.commit();
    return removed;
  }
  async items(): Promise<Base[]> {
    return [...this.entries];
  }
  async get(id: string): Promise<Base | null> {
    for (const x of this.entries) {
      if (x.id === id) return x;
      if (x instanceof Container) {
        const found = await x.get(id);
        if (found) return found;
      }
    }
    return null;
  }
  itemList(): Item[] {
    return this.entries.map((x) => x.toItem());
  }
  /** Pushes this container's entries to the runtime when it is part of the set menu. */
  async commit(): Promise<void> {
    const menu = activeMenu;
    if (!menu) return;
    try {
      if ((this as Base) === (menu as Base)) await menu.apply();
      else if (this instanceof Submenu && menu.contains(this)) await m.setSubmenuItems({ id: this.id, items: this.itemList() });
    } catch (e) {
      if (!notFound(e)) throw e;
      warnOnce("menu.setSubmenuItems", "the menu is not set; the change applies when it is");
    }
  }
}

export class Submenu extends Container {
  static async new(o: SubmenuOptions): Promise<Submenu> {
    return new Submenu(o);
  }
  override toItem(): Item {
    return { id: this.id, label: this.label || this.id, enabled: this.enabled, items: this.itemList() };
  }
}

export class Menu extends Container {
  static async new(o: MenuOptions = {}): Promise<Menu> {
    return new Menu(o);
  }
  static async default(): Promise<Menu> {
    return new Menu({});
  }
  async setAsWindowMenu(): Promise<Menu | null> {
    ensureListener();
    await m.setWindowMenu({ items: this.itemList() });
    activeMenu = this;
    this.asApp = false;
    return this;
  }
  async setAsAppMenu(): Promise<Menu | null> {
    ensureListener();
    await m.setWindowMenu({ items: this.runtimeItems(true) });
    activeMenu = this;
    this.asApp = true;
    return this;
  }
  private asApp = false;
  private runtimeItems(asApp: boolean): AppItem[] {
    if (!asApp) return this.itemList();
    return [{ role: "app", label: this.label || "Application", enabled: this.enabled, items: this.itemList() }];
  }
  /** Re-sets the menu after a change to the menu itself or to a role item. */
  async apply(): Promise<void> {
    if (activeMenu !== this) return;
    await m.setWindowMenu({ items: this.runtimeItems(this.asApp) });
  }
  async popup(_at?: unknown): Promise<void> {
    const id = await m.popup({ items: this.itemList() });
    if (id) dispatch(id);
  }
}
