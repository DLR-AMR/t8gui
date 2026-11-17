// Application state (Svelte 5 runes) and the actions that talk to the server and the viewer.

import { api, ApiError, onUnauthorized } from '../api/client';
import { connectEvents } from '../api/events';
import { elementId, type MeshPayload } from '../api/payload';
import type { ElementDetails, LogLine, PipelineObject, SessionStatus, Sources, Status } from '../api/types';
import { fieldValues, valueRange, type Legend } from '../viewer/coloring';
import { defaultDisplay, type DisplaySettings } from '../viewer/display';
import type { InteractionMode, SelectionOp, Viewer, ViewerTheme } from '../viewer/Viewer';

export type ThemeChoice = 'system' | 'light' | 'dark';
export type DialogName =
  | 'session'
  | 'crash'
  | 'open'
  | 'example'
  | 'p4est'
  | 'forest'
  | 'partition'
  | 'adapt'
  | 'elementData'
  | 'about'
  | 'report'
  | null;

/** Commands that change an object instead of creating one. */
const CHANGES_OBJECT = new Set(['object.rename', 'forest.add_data', 'forest.remove_data']);

/** Does a coloring field show element data that \a object has (the field itself, or one of its components)? */
function showsElementData(field: string, object: PipelineObject) {
  return (object.info.element_data ?? []).some((f) => field === `data:${f.name}` || field.startsWith(`data:${f.name}:`));
}

/** A question for the themed confirmation dialog (see AppState.confirm). */
export interface ConfirmRequest {
  title: string;
  /** More about the consequences; may be empty. */
  message: string;
  /** Label of the button that agrees. */
  action: string;
  /** The action destroys something: its button is red. */
  danger?: boolean;
  resolve: (ok: boolean) => void;
}

export interface Notice {
  id: number;
  kind: 'error' | 'info' | 'success';
  text: string;
  /** Milliseconds until it goes away by itself, 0 for never. */
  timeout: number;
}

export function load<T>(key: string, fallback: T): T {
  try {
    const value = localStorage.getItem(key);
    return value === null ? fallback : (JSON.parse(value) as T);
  } catch {
    return fallback;
  }
}

export function save(key: string, value: unknown) {
  try {
    localStorage.setItem(key, JSON.stringify(value));
  } catch {
    /* private mode or storage disabled */
  }
}

const MAX_LOG_LINES = 3000;

class AppState {
  status = $state<Status | null>(null);
  sources = $state<Sources | null>(null);
  logs = $state<LogLine[]>([]);
  connected = $state(false);
  authRequired = $state(false);
  busy = $state<{ cmd: string; since: number } | null>(null);
  replay = $state<{ done: number; total: number } | null>(null);

  activeId = $state<number | null>(null);
  visibility = $state<Record<number, boolean>>({});
  displays = $state<Record<number, DisplaySettings>>({});
  meshes = $state.raw<Record<number, MeshPayload>>({});
  loadingMeshes = $state<Record<number, boolean>>({});
  legends = $state.raw<Record<number, Legend>>({});

  selection = $state<{ objectId: number | null; cells: number[] }>({ objectId: null, cells: [] });
  details = $state.raw<ElementDetails | null>(null);
  /** The face of the selected element that is highlighted in the view. */
  highlightedFace = $state<number | null>(null);
  /** Draw the local coordinate system in the selected element. */
  showFrame = $state(load('t8gui.showFrame', false));
  hover = $state<{ objectId: number; cell: number } | null>(null);

  mode = $state<InteractionMode>('rotate');
  theme = $state<ThemeChoice>(load('t8gui.theme', 'system'));
  systemDark = $state(false);
  perspective = $state(true);
  consoleOpen = $state(load('t8gui.console', false));
  /** The selection panel starts closed and opens on the first selection, unless the user closed it. */
  selectionPanelOpen = $state(load('t8gui.selectionPanel', false));
  private selectionPanelClosed = false;
  /** Directory the Open dialog showed last, so that it opens there again. */
  openDirectory = $state<string>(load('t8gui.openDirectory', ''));
  dialog = $state<DialogName>(null);
  dialogContext = $state<Record<string, unknown>>({});
  confirmation = $state.raw<ConfirmRequest | null>(null);
  notices = $state<Notice[]>([]);
  private noticeTimers = new Map<number, number>();

  viewer: Viewer | null = null;
  private nextNotice = 1;
  private disconnect: (() => void) | null = null;

  get objects(): PipelineObject[] {
    return this.status?.objects ?? [];
  }

  get session(): SessionStatus | null {
    return this.status?.session ?? null;
  }

  get running(): boolean {
    return this.session?.state === 'running';
  }

  get active(): PipelineObject | null {
    return this.objects.find((o) => o.id === this.activeId) ?? null;
  }

  get effectiveTheme(): 'light' | 'dark' {
    return this.theme === 'system' ? (this.systemDark ? 'dark' : 'light') : this.theme;
  }

  object(id: number | null): PipelineObject | null {
    return id === null ? null : (this.objects.find((o) => o.id === id) ?? null);
  }

  // ---- Notices -----------------------------------------------------------------------------------

  /** Show a notice. Errors stay until dismissed; others go after \a timeout ms, counted while the pointer is not on
   * them (see holdNotice). */
  notify(kind: Notice['kind'], text: string, timeout = 3500) {
    // The command that crashed fails with the message the crash popup shows already.
    const session = this.session;
    if (this.dialog === 'crash' && session?.state === 'crashed' && session.message && text.includes(session.message)) return;
    const id = this.nextNotice++;
    this.notices = [...this.notices, { id, kind, text, timeout: kind === 'error' ? 0 : timeout }];
    this.holdNotice(id, false);
  }

  /** Pause (\a hold) or restart the timeout of a notice. */
  holdNotice(id: number, hold: boolean) {
    window.clearTimeout(this.noticeTimers.get(id));
    this.noticeTimers.delete(id);
    const timeout = this.notices.find((n) => n.id === id)?.timeout ?? 0;
    if (!hold && timeout > 0) this.noticeTimers.set(id, window.setTimeout(() => this.dismiss(id), timeout));
  }

  dismiss(id: number) {
    window.clearTimeout(this.noticeTimers.get(id));
    this.noticeTimers.delete(id);
    this.notices = this.notices.filter((n) => n.id !== id);
  }

  // ---- Startup -----------------------------------------------------------------------------------

  async init() {
    onUnauthorized(() => (this.authRequired = true));
    const media = window.matchMedia('(prefers-color-scheme: dark)');
    this.systemDark = media.matches;
    media.addEventListener('change', (e) => (this.systemDark = e.matches));
    try {
      this.status = await api.status();
    } catch (error) {
      if (!(error instanceof ApiError && error.status === 401)) this.notify('error', `Cannot reach the server: ${error}`);
      return;
    }
    this.logs = await api.logs().catch(() => []);
    this.disconnect = connectEvents({
      connection: (connected) => {
        const wasConnected = this.connected;
        this.connected = connected;
        if (connected && !wasConnected) void this.refreshStatus();
      },
      log: (line) => {
        const logs = this.logs.length >= MAX_LOG_LINES ? this.logs.slice(-MAX_LOG_LINES / 2) : this.logs;
        this.logs = [...logs, line];
      },
      session: (session) => this.onSession(session),
      busy: (event) => (this.busy = event.busy ? { cmd: event.cmd, since: Date.now() } : null),
      objects: (objects) => this.onObjects(objects),
      replay: (event) => (this.replay = event.done >= event.total ? null : event),
    });
    if (this.running) {
      await this.loadSources();
      this.onObjects(this.objects);
    } else if (this.session?.state !== 'starting') {
      this.dialog = this.session?.state === 'crashed' ? 'crash' : 'session';
    }
  }

  async refreshStatus() {
    try {
      this.status = await api.status();
      // The worker may have started while the event stream was not connected yet.
      if (this.running && !this.sources) await this.loadSources();
      this.onObjects(this.objects);
    } catch {
      /* reported by the request itself */
    }
  }

  private async loadSources() {
    try {
      this.sources = await api.sources();
    } catch (error) {
      this.notify('error', String(error));
    }
  }

  private onSession(session: SessionStatus) {
    const before = this.session?.state;
    if (this.status) this.status = { ...this.status, session };
    if (session.state === 'running' && before !== 'running') void this.loadSources();
    if (session.state === 'crashed' && before !== 'crashed') {
      const message = session.message;
      if (message) this.notices = this.notices.filter((n) => !n.text.includes(message));
      this.dialog = 'crash';
    }
  }

  /** Reconcile the pipeline objects with visibility, displays and loaded meshes. */
  private onObjects(objects: PipelineObject[]) {
    if (this.status) this.status = { ...this.status, objects };
    const ids = new Set(objects.map((o) => o.id));
    for (const key of Object.keys(this.meshes).map(Number)) {
      if (!ids.has(key)) {
        this.viewer?.removeMesh(key);
        const { [key]: _, ...rest } = this.meshes;
        this.meshes = rest;
      } else {
        // The object with this id may have been recreated (replay): reload its mesh.
        const known = objects.find((o) => o.id === key);
        const mesh = this.meshes[key];
        const elements = mesh.rank === null ? known?.info.num_elements : known?.info.elements_per_rank?.[mesh.rank];
        if (known && (mesh.numLocal !== elements || mesh.dataRevision !== (known.info.data_revision ?? 0))) {
          void this.loadMesh(key);
        }
      }
    }
    for (const object of objects) {
      if (!(object.id in this.displays)) {
        const display = defaultDisplay(object.kind, (object.info.min_level ?? 0) !== (object.info.max_level ?? 0));
        // A forest that carries the element data its parent shows shows it too, in the same color range, so that
        // the colors compare: adapting changes the range of the data (coarsening narrows it).
        const parent = this.displays[object.parent];
        if (parent && showsElementData(parent.coloring.field, object)) {
          display.coloring = $state.snapshot(parent.coloring);
          const parentMesh = this.meshes[object.parent];
          if (!display.coloring.range && parentMesh) display.coloring.range = valueRange(fieldValues(parentMesh, parent.coloring.field));
        }
        this.displays[object.id] = display;
      }
      if (!(object.id in this.visibility)) this.visibility[object.id] = false;
      // After a restart on fewer processes, a process view may name a process that no longer exists.
      const display = this.displays[object.id];
      if ((display.process ?? null) !== null && display.process! >= (this.session?.np ?? 1)) display.process = null;
    }
    if (this.activeId !== null && !ids.has(this.activeId)) this.activeId = null;
    if (this.selection.objectId !== null && !ids.has(this.selection.objectId)) this.clearSelection();
    if (objects.length > 0 && !objects.some((o) => this.visibility[o.id])) {
      // Nothing visible (fresh page load): show the newest leaf.
      this.show(objects[objects.length - 1].id, true);
    }
    for (const object of objects) if (this.visibility[object.id] && !this.meshes[object.id]) void this.loadMesh(object.id);
  }

  // ---- Session -----------------------------------------------------------------------------------

  async startSession(np: number, replay = true) {
    save('t8gui.np', np);
    try {
      this.status = await api.start(np, replay);
      this.dialog = null;
      await this.loadSources();
      this.onObjects(this.objects);
      this.notify('success', `t8code is running on ${np} process${np === 1 ? '' : 'es'}`);
    } catch (error) {
      this.notify('error', String(error instanceof Error ? error.message : error));
      await this.refreshStatus();
    }
  }

  async stopSession() {
    await api.stop().catch((e) => this.notify('error', String(e)));
    await this.refreshStatus();
  }

  async killWorker() {
    await api.kill().catch((e) => this.notify('error', String(e)));
  }

  // ---- Commands ----------------------------------------------------------------------------------

  /** Run a command; on success the new object becomes active and visible and its parent is hidden. An error is
   * shown as a notice, unless \a quiet or handed to \a onError. */
  async run<T = unknown>(
    cmd: string,
    args: Record<string, unknown>,
    options: { quiet?: boolean; onError?: (message: string) => void } = {},
  ): Promise<T | null> {
    try {
      const result = await api.command<T>(cmd, args);
      const created = result as unknown as PipelineObject;
      if (created && typeof created === 'object' && 'id' in created && 'kind' in created && !CHANGES_OBJECT.has(cmd)) {
        await this.refreshStatus();
        if (created.parent >= 0) this.visibility[created.parent] = false;
        this.show(created.id, true);
        if (created.parent >= 0) this.viewer?.setVisible(created.parent, false);
      }
      return result;
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      if (options.onError) options.onError(message);
      else if (!options.quiet) this.notify('error', message);
      return null;
    }
  }

  async rename(id: number, name: string) {
    await this.run('object.rename', { id, name });
  }

  /** Create (or replace) element data on a forest and color the forest by it. */
  async addElementData(forest: number, args: { name: string; kind: string; params: Record<string, unknown> }, onError: (message: string) => void) {
    const result = await this.run<PipelineObject>('forest.add_data', { forest, ...args }, { onError });
    if (!result) return null;
    // The mesh with the new data is drawn with this coloring; until it arrives, the old mesh keeps its colors.
    const display = this.displays[forest];
    if (display) {
      display.coloring.field = `data:${args.name}`;
      display.coloring.range = null;
      if (this.meshes[forest]?.dataRevision === result.info.data_revision) void this.viewer?.setDisplay(forest, $state.snapshot(display));
    }
    this.show(forest, true);
    await this.refreshStatus();
    return result;
  }

  async removeElementData(forest: number, name: string) {
    if (await this.run('forest.remove_data', { forest, name })) await this.refreshStatus();
  }

  /** Write an object with t8code's VTK writer next to the server's working directory. */
  async exportVtk(object: PipelineObject) {
    const result = await this.run<{ prefix: string }>('object.export_vtk', { id: object.id, name: object.name });
    if (result) this.notify('success', `Wrote ${result.prefix}.pvtu / .vtu`, 8000);
  }

  async remove(id: number) {
    const result = await this.run<{ deleted: number[] }>('object.delete', { id });
    if (result) {
      for (const deleted of result.deleted) {
        this.viewer?.removeMesh(deleted);
        delete this.visibility[deleted];
        delete this.displays[deleted];
      }
      await this.refreshStatus();
    }
  }

  // ---- State files -------------------------------------------------------------------------------

  /** Download the pipeline (journal) and the display settings as a JSON file. */
  async saveState() {
    try {
      const state = await api.state();
      const file = {
        ...state,
        displays: $state.snapshot(this.displays),
        visibility: $state.snapshot(this.visibility),
        np: this.session?.np ?? 1,
      };
      const link = document.createElement('a');
      link.href = URL.createObjectURL(new Blob([JSON.stringify(file, null, 2)], { type: 'application/json' }));
      link.download = `t8gui-state-${new Date().toISOString().slice(0, 10)}.json`;
      link.click();
      URL.revokeObjectURL(link.href);
    } catch (error) {
      this.notify('error', String(error instanceof Error ? error.message : error));
    }
  }

  /** Restart the worker and replay a saved pipeline. Object ids are reproduced, so display settings apply. */
  async loadState(file: File) {
    try {
      const state = JSON.parse(await file.text());
      for (const id of Object.keys(this.meshes)) this.viewer?.removeMesh(Number(id));
      this.meshes = {};
      this.status = await api.setState(state);
      this.displays = state.displays ?? {};
      this.visibility = state.visibility ?? {};
      this.clearSelection();
      this.onObjects(this.objects);
      this.notify('success', `Restored ${state.journal?.length ?? 0} pipeline steps`);
    } catch (error) {
      this.notify('error', `Could not load the state: ${error instanceof Error ? error.message : error}`);
      await this.refreshStatus();
    }
  }

  // ---- Objects and meshes ------------------------------------------------------------------------

  setActive(id: number | null) {
    this.activeId = id;
  }

  show(id: number, makeActive = false) {
    this.visibility[id] = true;
    if (makeActive) this.activeId = id;
    if (this.meshes[id]) this.viewer?.setVisible(id, true);
    else void this.loadMesh(id);
  }

  toggleVisibility(id: number) {
    if (this.visibility[id]) {
      this.visibility[id] = false;
      this.viewer?.setVisible(id, false);
    } else {
      this.show(id);
    }
  }

  async loadMesh(id: number) {
    if (this.loadingMeshes[id] || !this.viewer) return;
    this.loadingMeshes[id] = true;
    const fitAfter = Object.keys(this.meshes).length === 0;
    const process = this.displays[id]?.process ?? null;
    const curved = this.curved(id);
    try {
      const buffer = await api.mesh(id, process, curved);
      const display = $state.snapshot(this.displays[id]) ?? defaultDisplay(this.object(id)?.kind ?? 'forest');
      const mesh = await this.viewer.setMesh(id, buffer, display);
      if (mesh) {
        this.meshes = { ...this.meshes, [id]: mesh };
        // The display may have changed while the mesh was built (e.g. to new element data).
        const now = $state.snapshot(this.displays[id]);
        if (now && JSON.stringify(now) !== JSON.stringify(display)) void this.viewer.setDisplay(id, now);
        this.viewer.setVisible(id, !!this.visibility[id]);
        if (fitAfter) {
          // Flat meshes are easiest to read from above.
          const flat = Math.abs(mesh.bbox[5] - mesh.bbox[2]) <= 1e-9 * Math.max(1, Math.abs(mesh.bbox[3] - mesh.bbox[0]), Math.abs(mesh.bbox[4] - mesh.bbox[1]));
          if (mesh.dim <= 2 && flat) this.viewer.setView('-z');
          else this.viewer.fit();
        }
      }
    } catch (error) {
      this.notify('error', `Loading object ${id} failed: ${error instanceof Error ? error.message : error}`);
    } finally {
      this.loadingMeshes[id] = false;
    }
    // Another process, or curved elements, were chosen while this one loaded.
    if (((this.displays[id]?.process ?? null) !== process || this.curved(id) !== curved) && this.object(id)) void this.loadMesh(id);
  }

  /** Whether the elements of an object are drawn curved: if chosen and its geometry is not linear. */
  curved(id: number): boolean {
    return !!this.displays[id]?.curved && !!this.object(id)?.info.curved_geometry;
  }

  /** Draw the elements of an object curved or straight. The curved mesh has the middles of the edges, so it is loaded
   * again. */
  setCurved(id: number, curved: boolean) {
    const display = this.displays[id];
    if (!display || !!display.curved === curved) return;
    display.curved = curved;
    void this.loadMesh(id);
  }

  /** Show only what process \a process holds of an object, with its ghosts (null: everything). The cells change, so
   * the selection and the hidden cells of the object are dropped. */
  setProcess(id: number, process: number | null) {
    const display = this.displays[id];
    if (!display || (display.process ?? null) === process) return;
    display.process = process;
    display.hidden = [];
    if (this.selection.objectId === id) this.clearSelection();
    void this.loadMesh(id);
  }

  updateDisplay(id: number, change: (display: DisplaySettings) => void) {
    const display = this.displays[id];
    if (!display) return;
    change(display);
    void this.viewer?.setDisplay(id, $state.snapshot(display));
  }

  get hiddenCells(): Record<number, number[]> {
    const result: Record<number, number[]> = {};
    for (const [id, display] of Object.entries(this.displays)) result[Number(id)] = display.hidden;
    return result;
  }

  setHiddenCells(id: number, cells: number[]) {
    this.updateDisplay(id, (d) => (d.hidden = cells));
  }

  showAllCells() {
    for (const [id, display] of Object.entries(this.displays)) {
      if (display.hidden.length > 0) this.setHiddenCells(Number(id), []);
    }
  }

  onLegend(id: number) {
    const actor = this.viewer?.actors.get(id);
    if (actor) this.legends = { ...this.legends, [id]: actor.legend };
  }

  // ---- Selection ---------------------------------------------------------------------------------

  select(objectId: number | null, cells: number[], op: SelectionOp) {
    if (objectId === null) {
      if (op === 'replace') this.clearSelection();
      return;
    }
    let next: Set<number>;
    if (op === 'replace' || this.selection.objectId !== objectId) next = new Set(cells);
    else {
      next = new Set(this.selection.cells);
      for (const cell of cells) {
        if (op === 'toggle' && next.has(cell)) next.delete(cell);
        else next.add(cell);
      }
    }
    this.selection = { objectId, cells: [...next].sort((a, b) => a - b) };
    if (next.size > 0 && !this.selectionPanelOpen && !this.selectionPanelClosed) this.selectionPanelOpen = true;
    this.activeId = objectId;
    this.viewer?.setSelection(objectId, next);
    void this.loadDetails();
  }

  clearSelection() {
    this.selection = { objectId: null, cells: [] };
    this.setDetails(null);
    for (const id of Object.keys(this.meshes)) this.viewer?.setSelection(Number(id), []);
  }

  setShowFrame(show: boolean) {
    this.showFrame = show;
    save('t8gui.showFrame', show);
    this.viewer?.setElementOverlay(this.details, this.highlightedFace, show);
  }

  /** Highlight a face of the selected element in the view; the same face again clears it. */
  toggleFace(face: number) {
    this.highlightedFace = this.highlightedFace === face ? null : face;
    this.viewer?.setElementOverlay(this.details, this.highlightedFace, this.showFrame);
  }

  /** The details of the selected element, which the viewer draws a face and the local coordinate system of. */
  private setDetails(details: ElementDetails | null) {
    this.details = details;
    this.highlightedFace = null;
    this.viewer?.setElementOverlay(details, null, this.showFrame);
  }

  private async loadDetails() {
    const { objectId, cells } = this.selection;
    if (objectId === null || cells.length !== 1) {
      this.setDetails(null);
      return;
    }
    try {
      const mesh = this.meshes[objectId];
      const details = await api.element(objectId, mesh ? elementId(mesh, cells[0]) : cells[0]);
      if (this.selection.objectId === objectId && this.selection.cells[0] === cells[0]) this.setDetails(details);
    } catch (error) {
      this.setDetails(null);
      this.notify('error', String(error instanceof Error ? error.message : error));
    }
  }

  // ---- Theme and preferences ---------------------------------------------------------------------

  setTheme(theme: ThemeChoice) {
    this.theme = theme;
    save('t8gui.theme', theme);
  }

  setConsoleOpen(open: boolean) {
    this.consoleOpen = open;
    save('t8gui.console', open);
  }

  setSelectionPanelOpen(open: boolean) {
    this.selectionPanelOpen = open;
    if (!open) this.selectionPanelClosed = true;
    save('t8gui.selectionPanel', open);
  }

  setOpenDirectory(path: string) {
    this.openDirectory = path;
    save('t8gui.openDirectory', path);
  }

  lastNp(): number {
    const server = this.status?.server;
    return load('t8gui.np', server?.launcher === 'none' ? 1 : Math.min(4, server?.cores ?? 1));
  }

  openDialog(name: DialogName, context: Record<string, unknown> = {}) {
    this.dialogContext = context;
    this.dialog = name;
  }

  /** Ask in a dialog, over the dialog that may be open; resolves to true if the user agrees. */
  confirm(request: Omit<ConfirmRequest, 'resolve'>): Promise<boolean> {
    return new Promise((resolve) => {
      this.confirmation = { ...request, resolve };
    });
  }

  viewerTheme(): ViewerTheme {
    const style = getComputedStyle(document.documentElement);
    const css = (name: string) => style.getPropertyValue(name).trim();
    return {
      theme: this.effectiveTheme,
      edge: css('--mesh-edge'),
      wire: css('--mesh-wire'),
      selection: css('--mesh-selection'),
      axisLabel: css('--axis-label'),
      backgroundTop: css('--viewport-top'),
      backgroundBottom: css('--viewport-bottom'),
    };
  }

  dispose() {
    this.disconnect?.();
  }
}

export const app = new AppState();
