// The 3D viewport: renders the visible pipeline objects on demand, maps mouse input to camera operations or
// selection depending on the interaction mode, and picks cells through an id render pass.

import * as THREE from 'three';
import { decodePayload, type MeshPayload } from '../api/payload';
import type { ElementDetails } from '../api/types';
import { AXIS_COLORS } from './colormaps';
import { buildElementOverlay, disposeOverlay, setOverlayResolution } from './elementOverlay';
import { CameraController } from './cameraController';
import type { DisplaySettings } from './display';
import { MeshActor, type ThemeColors } from './MeshActor';
import { MeshWorkerClient } from './meshWorkerClient';

export type InteractionMode = 'rotate' | 'pan' | 'zoom' | 'select';
export type ViewName = '+x' | '-x' | '+y' | '-y' | '+z' | '-z' | 'iso';
export type SelectionOp = 'replace' | 'add' | 'toggle';

export interface ViewerCallbacks {
  /** Cells picked by a click or box in select mode. */
  select?: (objectId: number | null, cells: number[], op: SelectionOp) => void;
  /** Cell under the cursor (throttled). */
  hover?: (objectId: number | null, cell: number | null) => void;
  /** Coloring legend of an object changed. */
  legend?: (objectId: number) => void;
}

export interface ViewerTheme extends ThemeColors {
  axisLabel: string;
  /** Colors of the viewport's background gradient, which is drawn by the page behind the transparent canvas. */
  backgroundTop: string;
  backgroundBottom: string;
}

interface Drag {
  button: number;
  action: 'rotate' | 'pan' | 'zoom' | 'roll' | 'select';
  startX: number;
  startY: number;
  lastX: number;
  lastY: number;
  moved: boolean;
  op: SelectionOp;
}

export class Viewer {
  readonly renderer: THREE.WebGLRenderer;
  readonly scene = new THREE.Scene();
  readonly controller: CameraController;
  readonly actors = new Map<number, MeshActor>();
  private readonly worker = new MeshWorkerClient();
  private readonly worldOffset = new THREE.Vector3();
  private hasOffset = false;
  private readonly pickTarget = new THREE.WebGLRenderTarget(1, 1, { depthBuffer: true });
  private pickDirty = true;
  private renderQueued = false;
  private mode: InteractionMode = 'rotate';
  private drag: Drag | null = null;
  private readonly selectionBox: HTMLDivElement;
  private readonly resizeObserver: ResizeObserver;
  private hoverTimer = 0;
  private theme: ViewerTheme;
  private readonly axesScene = new THREE.Scene();
  private readonly axesCamera = new THREE.OrthographicCamera(-1.6, 1.6, 1.6, -1.6, 0.1, 10);
  private readonly axes = new THREE.Group();
  private overlay: THREE.Group | null = null;
  private overlayInput: { details: ElementDetails; face: number | null; showFrame: boolean } | null = null;
  private readonly loading = new Map<number, number>();
  private disposed = false;

  constructor(
    private readonly container: HTMLElement,
    private readonly callbacks: ViewerCallbacks,
    theme: ViewerTheme,
  ) {
    this.theme = theme;
    this.renderer = new THREE.WebGLRenderer({ antialias: true, alpha: true, preserveDrawingBuffer: false });
    this.renderer.setPixelRatio(Math.min(window.devicePixelRatio, 2));
    this.renderer.autoClear = false;
    const canvas = this.renderer.domElement;
    canvas.className = 'viewer-canvas';
    canvas.tabIndex = 0;
    container.appendChild(canvas);
    this.selectionBox = document.createElement('div');
    this.selectionBox.className = 'selection-box';
    container.appendChild(this.selectionBox);

    const perspective = new THREE.PerspectiveCamera(30, 1, 0.01, 100);
    perspective.position.set(1.6, 1.3, 2.2);
    perspective.lookAt(0, 0, 0);
    const orthographic = new THREE.OrthographicCamera(-1, 1, 1, -1, 0.01, 100);
    this.controller = new CameraController(perspective, orthographic);
    this.scene.background = null;
    this.buildAxes();

    canvas.addEventListener('pointerdown', this.onPointerDown);
    canvas.addEventListener('pointermove', this.onPointerMove);
    canvas.addEventListener('pointerup', this.onPointerUp);
    canvas.addEventListener('pointercancel', this.onPointerUp);
    canvas.addEventListener('pointerleave', () => this.callbacks.hover?.(null, null));
    canvas.addEventListener('wheel', this.onWheel, { passive: false });
    canvas.addEventListener('dblclick', this.onDoubleClick);
    canvas.addEventListener('contextmenu', (event) => event.preventDefault());
    this.resizeObserver = new ResizeObserver(() => this.resize());
    this.resizeObserver.observe(container);
    this.resize();
  }

  dispose() {
    this.disposed = true;
    this.resizeObserver.disconnect();
    for (const actor of this.actors.values()) actor.dispose();
    this.actors.clear();
    this.worker.terminate();
    if (this.overlay) disposeOverlay(this.overlay);
    this.pickTarget.dispose();
    this.renderer.dispose();
    this.renderer.domElement.remove();
    this.selectionBox.remove();
  }

  // ---- Objects ---------------------------------------------------------------------------------------

  /** Load (or replace) the mesh of an object. Resolves to the decoded payload. */
  async setMesh(objectId: number, buffer: ArrayBuffer, display: DisplaySettings): Promise<MeshPayload | null> {
    const ticket = (this.loading.get(objectId) ?? 0) + 1;
    this.loading.set(objectId, ticket);
    const mesh = decodePayload(buffer);
    const { key, info } = await this.worker.load(buffer);
    if (this.disposed || this.loading.get(objectId) !== ticket) {
      this.worker.dispose(key);
      return null;
    }
    const previous = this.actors.get(objectId);
    const visible = previous ? previous.group.visible : true;
    const actor = new MeshActor(objectId, mesh, key, info, this.worker, display);
    if (!this.hasOffset) {
      this.worldOffset.fromArray(mesh.origin);
      this.hasOffset = true;
    }
    actor.group.position.set(
      mesh.origin[0] - this.worldOffset.x,
      mesh.origin[1] - this.worldOffset.y,
      mesh.origin[2] - this.worldOffset.z,
    );
    actor.group.visible = visible;
    await actor.rebuild(true);
    actor.recolor(this.theme);
    actor.updateCurve(this.theme.theme);
    if (previous) this.removeMesh(objectId, false);
    this.actors.set(objectId, actor);
    this.scene.add(actor.group);
    this.callbacks.legend?.(objectId);
    this.invalidate();
    return mesh;
  }

  removeMesh(objectId: number, invalidate = true) {
    const actor = this.actors.get(objectId);
    if (!actor) return;
    this.scene.remove(actor.group);
    actor.dispose();
    this.actors.delete(objectId);
    if (invalidate) this.invalidate();
  }

  hasMesh(objectId: number) {
    return this.actors.has(objectId);
  }

  setVisible(objectId: number, visible: boolean) {
    const actor = this.actors.get(objectId);
    if (actor && actor.group.visible !== visible) {
      actor.group.visible = visible;
      this.invalidate();
    }
  }

  async setDisplay(objectId: number, display: DisplaySettings) {
    const actor = this.actors.get(objectId);
    if (!actor) return;
    const previous = actor.display;
    actor.display = structuredClone(display);
    const rebuilt = await actor.rebuild();
    actor.applyRepresentation();
    if (rebuilt || previous.sfcCurve !== display.sfcCurve) actor.updateCurve(this.theme.theme);
    if (rebuilt || JSON.stringify(previous.coloring) !== JSON.stringify(display.coloring)) {
      actor.recolor(this.theme);
      this.callbacks.legend?.(objectId);
    }
    this.invalidate();
  }

  setSelection(objectId: number, cells: Iterable<number>) {
    for (const [id, actor] of this.actors) actor.setSelection(id === objectId ? cells : []);
    this.invalidate(false);
  }

  /** Highlight \a face of the selected element (if not null) and with \a showFrame draw its local axes; or draw
   * nothing for no \a details. */
  setElementOverlay(details: ElementDetails | null, face: number | null, showFrame: boolean) {
    this.overlayInput = details && { details, face, showFrame };
    this.rebuildOverlay();
    this.invalidate(false);
  }

  private rebuildOverlay() {
    if (this.overlay) {
      this.scene.remove(this.overlay);
      disposeOverlay(this.overlay);
      this.overlay = null;
    }
    if (!this.overlayInput) return;
    const { details, face, showFrame } = this.overlayInput;
    this.overlay = buildElementOverlay(details, face, showFrame, this.theme.selection, this.worldOffset);
    this.scene.add(this.overlay);
  }

  setTheme(theme: ViewerTheme) {
    this.theme = theme;
    this.rebuildOverlay();
    for (const actor of this.actors.values()) {
      actor.recolor(theme);
      actor.updateCurve(theme.theme);
    }
    this.updateAxesLabels();
    this.invalidate(false);
    for (const id of this.actors.keys()) this.callbacks.legend?.(id);
  }

  setMode(mode: InteractionMode) {
    this.mode = mode;
    this.renderer.domElement.dataset.mode = mode;
  }

  // ---- Camera ----------------------------------------------------------------------------------------

  /** Bounding box of the visible objects in world coordinates. */
  private visibleBounds(): THREE.Box3 | null {
    const box = new THREE.Box3();
    for (const actor of this.actors.values()) {
      if (!actor.group.visible) continue;
      const m = actor.mesh;
      const min = new THREE.Vector3(m.bbox[0], m.bbox[1], m.bbox[2]).sub(this.worldOffset);
      const max = new THREE.Vector3(m.bbox[3], m.bbox[4], m.bbox[5]).sub(this.worldOffset);
      box.expandByPoint(min).expandByPoint(max);
    }
    return box.isEmpty() ? null : box;
  }

  fit() {
    const box = this.visibleBounds();
    if (!box) return;
    const size = this.renderer.getSize(new THREE.Vector2());
    this.controller.fit(box, size.x / Math.max(size.y, 1));
    this.invalidate();
  }

  setView(view: ViewName) {
    const directions: Record<ViewName, [THREE.Vector3, THREE.Vector3]> = {
      '+x': [new THREE.Vector3(1, 0, 0), new THREE.Vector3(0, 0, 1)],
      '-x': [new THREE.Vector3(-1, 0, 0), new THREE.Vector3(0, 0, 1)],
      '+y': [new THREE.Vector3(0, 1, 0), new THREE.Vector3(0, 0, 1)],
      '-y': [new THREE.Vector3(0, -1, 0), new THREE.Vector3(0, 0, 1)],
      '+z': [new THREE.Vector3(0, 0, 1), new THREE.Vector3(0, 1, 0)],
      '-z': [new THREE.Vector3(0, 0, -1), new THREE.Vector3(0, 1, 0)],
      iso: [new THREE.Vector3(-1, -1, -1), new THREE.Vector3(0, 0, 1)],
    };
    const [direction, up] = directions[view];
    this.controller.setView(direction, up);
    this.fit();
  }

  setProjection(perspective: boolean) {
    this.controller.usePerspective = perspective;
    this.invalidate();
  }

  set2d(locked: boolean) {
    this.controller.lock2d = locked;
    if (locked) this.setView('-z');
  }

  /** Turn the view towards a cell and rotate about it from now on. */
  focusCell(objectId: number, cell: number) {
    const actor = this.actors.get(objectId);
    if (!actor || cell >= actor.numCells) return;
    this.controller.setPivot(actor.centroid(cell).add(actor.group.position));
    this.invalidate();
  }

  // ---- Rendering -------------------------------------------------------------------------------------

  private resize() {
    const width = Math.max(1, this.container.clientWidth);
    const height = Math.max(1, this.container.clientHeight);
    this.renderer.setSize(width, height, false);
    this.renderer.domElement.style.width = `${width}px`;
    this.renderer.domElement.style.height = `${height}px`;
    this.invalidate();
  }

  /** Schedule a redraw. \a geometryChanged also invalidates the pick buffer. */
  invalidate(geometryChanged = true) {
    if (geometryChanged) this.pickDirty = true;
    if (this.renderQueued || this.disposed) return;
    this.renderQueued = true;
    requestAnimationFrame(() => {
      this.renderQueued = false;
      this.render();
    });
  }

  private render() {
    const renderer = this.renderer;
    const size = renderer.getSize(new THREE.Vector2());
    const box = this.visibleBounds();
    if (box) this.controller.sceneRadius = Math.max(box.getBoundingSphere(new THREE.Sphere()).radius, 1e-9);
    this.controller.sync(size.x / size.y);
    const ratio = renderer.getPixelRatio();
    for (const actor of this.actors.values()) actor.setResolution(size.x * ratio, size.y * ratio);
    if (this.overlay) setOverlayResolution(this.overlay, size.x * ratio, size.y * ratio);
    // The canvas is transparent; the viewport's CSS gradient shows through.
    renderer.setRenderTarget(null);
    renderer.setScissorTest(false);
    renderer.setClearColor(0x000000, 0);
    renderer.clear();
    renderer.render(this.scene, this.controller.camera);
    this.renderAxes(size);
  }

  private buildAxes() {
    const colors = AXIS_COLORS;
    const directions = [new THREE.Vector3(1, 0, 0), new THREE.Vector3(0, 1, 0), new THREE.Vector3(0, 0, 1)];
    directions.forEach((direction, i) => {
      const arrow = new THREE.ArrowHelper(direction, new THREE.Vector3(), 1, colors[i], 0.28, 0.14);
      this.axes.add(arrow);
    });
    this.axesScene.add(this.axes);
    this.updateAxesLabels();
  }

  private updateAxesLabels() {
    for (const child of [...this.axes.children]) {
      if (child instanceof THREE.Sprite) {
        this.axes.remove(child);
        (child.material as THREE.SpriteMaterial).map?.dispose();
        child.material.dispose();
      }
    }
    ['X', 'Y', 'Z'].forEach((label, i) => {
      const canvas = document.createElement('canvas');
      canvas.width = canvas.height = 64;
      const context = canvas.getContext('2d')!;
      context.font = '700 46px system-ui, sans-serif';
      context.textAlign = 'center';
      context.textBaseline = 'middle';
      context.fillStyle = this.theme.axisLabel;
      context.fillText(label, 32, 34);
      const sprite = new THREE.Sprite(new THREE.SpriteMaterial({ map: new THREE.CanvasTexture(canvas), depthTest: false }));
      sprite.scale.setScalar(0.62);
      sprite.position.setComponent(i, 1.38);
      this.axes.add(sprite);
    });
  }

  private renderAxes(size: THREE.Vector2) {
    const pixels = 96;
    const camera = this.controller.perspective;
    const direction = camera.position.clone().sub(this.controller.pivot).normalize();
    this.axesCamera.position.copy(direction.multiplyScalar(4));
    this.axesCamera.up.copy(camera.up);
    this.axesCamera.lookAt(0, 0, 0);
    const renderer = this.renderer;
    renderer.setScissorTest(true);
    renderer.setViewport(8, 8, pixels, pixels);
    renderer.setScissor(8, 8, pixels, pixels);
    renderer.clearDepth();
    renderer.render(this.axesScene, this.axesCamera);
    renderer.setScissorTest(false);
    renderer.setViewport(0, 0, size.x, size.y);
  }

  /** Render the current view into a PNG, on the viewport's background. */
  screenshot(): Promise<Blob | null> {
    this.render();
    const view = this.renderer.domElement;
    const image = document.createElement('canvas');
    image.width = view.width;
    image.height = view.height;
    const context = image.getContext('2d');
    if (!context) return Promise.resolve(null);
    const background = context.createLinearGradient(0, 0, 0, image.height);
    background.addColorStop(0, this.theme.backgroundTop);
    background.addColorStop(1, this.theme.backgroundBottom);
    context.fillStyle = background;
    context.fillRect(0, 0, image.width, image.height);
    // Right after render(): the drawing buffer is not preserved until the next frame.
    context.drawImage(view, 0, 0);
    return new Promise((resolve) => image.toBlob(resolve, 'image/png'));
  }

  // ---- Picking ---------------------------------------------------------------------------------------

  private renderPickBuffer() {
    const renderer = this.renderer;
    const pixelRatio = renderer.getPixelRatio();
    const size = renderer.getSize(new THREE.Vector2());
    const width = Math.floor(size.x * pixelRatio);
    const height = Math.floor(size.y * pixelRatio);
    if (this.pickTarget.width !== width || this.pickTarget.height !== height) this.pickTarget.setSize(width, height);
    let base = 0;
    const bases: [number, MeshActor][] = [];
    for (const actor of this.actors.values()) {
      actor.usePickMaterials(true, base);
      bases.push([base, actor]);
      base += actor.numCells;
    }
    this.controller.sync(size.x / size.y);
    // The overlay is not something to pick.
    if (this.overlay) this.overlay.visible = false;
    renderer.setRenderTarget(this.pickTarget);
    renderer.setClearColor(0x000000, 0);
    renderer.clear();
    renderer.render(this.scene, this.controller.camera);
    renderer.setRenderTarget(null);
    if (this.overlay) this.overlay.visible = true;
    for (const actor of this.actors.values()) actor.usePickMaterials(false, 0);
    this.pickBases = bases;
    this.pickDirty = false;
  }

  private pickBases: [number, MeshActor][] = [];

  private decode(id: number): [MeshActor, number] | null {
    if (id === 0) return null;
    const index = id - 1;
    for (const [base, actor] of this.pickBases) {
      if (index >= base && index < base + actor.numCells) return [actor, index - base];
    }
    return null;
  }

  /** Cells under a rectangle in CSS pixels relative to the canvas (a 1x1 rectangle picks one cell). */
  pickRect(x0: number, y0: number, x1: number, y1: number): Map<number, Set<number>> {
    if (this.pickDirty) this.renderPickBuffer();
    const ratio = this.renderer.getPixelRatio();
    const height = this.pickTarget.height;
    const left = Math.max(0, Math.floor(Math.min(x0, x1) * ratio));
    const right = Math.min(this.pickTarget.width, Math.ceil(Math.max(x0, x1) * ratio) + 1);
    const topCss = Math.min(y0, y1);
    const bottomCss = Math.max(y0, y1);
    const bottom = Math.max(0, Math.floor(height - bottomCss * ratio) - 1);
    const top = Math.min(height, Math.ceil(height - topCss * ratio));
    const w = Math.max(1, right - left);
    const h = Math.max(1, top - bottom);
    const pixels = new Uint8Array(4 * w * h);
    this.renderer.readRenderTargetPixels(this.pickTarget, left, bottom, w, h, pixels);
    const result = new Map<number, Set<number>>();
    let last = -1;
    for (let i = 0; i < w * h; i++) {
      const id = (pixels[4 * i] | (pixels[4 * i + 1] << 8) | (pixels[4 * i + 2] << 16) | (pixels[4 * i + 3] << 24)) >>> 0;
      if (id === last || id === 0) continue;
      last = id;
      const hit = this.decode(id);
      if (!hit) continue;
      const [actor, cell] = hit;
      if (!result.has(actor.objectId)) result.set(actor.objectId, new Set());
      result.get(actor.objectId)!.add(cell);
    }
    return result;
  }

  pick(x: number, y: number): [number, number] | null {
    if (this.pickDirty) this.renderPickBuffer();
    const ratio = this.renderer.getPixelRatio();
    const px = Math.floor(x * ratio);
    const py = Math.floor(this.pickTarget.height - y * ratio - 1);
    if (px < 0 || py < 0 || px >= this.pickTarget.width || py >= this.pickTarget.height) return null;
    const pixel = new Uint8Array(4);
    this.renderer.readRenderTargetPixels(this.pickTarget, px, py, 1, 1, pixel);
    const id = (pixel[0] | (pixel[1] << 8) | (pixel[2] << 16) | (pixel[3] << 24)) >>> 0;
    const hit = this.decode(id);
    return hit ? [hit[0].objectId, hit[1]] : null;
  }

  // ---- Input -----------------------------------------------------------------------------------------

  private localPosition(event: PointerEvent | MouseEvent | WheelEvent): [number, number] {
    const rect = this.renderer.domElement.getBoundingClientRect();
    return [event.clientX - rect.left, event.clientY - rect.top];
  }

  private onPointerDown = (event: PointerEvent) => {
    const canvas = this.renderer.domElement;
    canvas.focus();
    canvas.setPointerCapture(event.pointerId);
    const [x, y] = this.localPosition(event);
    let action: Drag['action'];
    if (event.button === 1) action = 'pan';
    else if (event.button === 2) action = 'zoom';
    else if (this.mode === 'select') action = 'select';
    else if (event.shiftKey) action = 'pan';
    else if (event.ctrlKey || event.metaKey) action = this.mode === 'rotate' ? 'roll' : 'zoom';
    else action = this.mode;
    const op: SelectionOp = event.shiftKey ? 'add' : event.ctrlKey || event.metaKey ? 'toggle' : 'replace';
    this.drag = { button: event.button, action, startX: x, startY: y, lastX: x, lastY: y, moved: false, op };
  };

  private onPointerMove = (event: PointerEvent) => {
    const [x, y] = this.localPosition(event);
    const drag = this.drag;
    if (!drag) {
      this.scheduleHover(x, y);
      return;
    }
    const dx = x - drag.lastX;
    const dy = y - drag.lastY;
    if (Math.abs(x - drag.startX) + Math.abs(y - drag.startY) > 3) drag.moved = true;
    drag.lastX = x;
    drag.lastY = y;
    const height = this.container.clientHeight;
    switch (drag.action) {
      case 'rotate':
        this.controller.rotate(dx, dy, height);
        break;
      case 'roll':
        this.controller.roll(dx, height);
        break;
      case 'pan':
        this.controller.pan(dx, dy, height);
        break;
      case 'zoom':
        this.controller.dolly(Math.exp(dy * 0.005));
        break;
      case 'select':
        if (drag.moved) this.showSelectionBox(drag.startX, drag.startY, x, y);
        return;
    }
    this.invalidate();
  };

  private onPointerUp = (event: PointerEvent) => {
    const drag = this.drag;
    this.drag = null;
    if (!drag) return;
    this.renderer.domElement.releasePointerCapture?.(event.pointerId);
    if (drag.action !== 'select') return;
    this.selectionBox.style.display = 'none';
    const [x, y] = this.localPosition(event);
    if (!drag.moved) {
      const hit = this.pick(x, y);
      this.callbacks.select?.(hit ? hit[0] : null, hit ? [hit[1]] : [], drag.op);
      return;
    }
    const hits = this.pickRect(drag.startX, drag.startY, x, y);
    if (hits.size === 0) {
      this.callbacks.select?.(null, [], drag.op);
      return;
    }
    // A box selects in the object with the most hits.
    const [objectId, cells] = [...hits.entries()].sort((a, b) => b[1].size - a[1].size)[0];
    this.callbacks.select?.(objectId, [...cells], drag.op);
  };

  private showSelectionBox(x0: number, y0: number, x1: number, y1: number) {
    const box = this.selectionBox;
    box.style.display = 'block';
    box.style.left = `${Math.min(x0, x1)}px`;
    box.style.top = `${Math.min(y0, y1)}px`;
    box.style.width = `${Math.abs(x1 - x0)}px`;
    box.style.height = `${Math.abs(y1 - y0)}px`;
  }

  private onWheel = (event: WheelEvent) => {
    event.preventDefault();
    const [x, y] = this.localPosition(event);
    const rect = this.renderer.domElement.getBoundingClientRect();
    const ndc = new THREE.Vector2((x / rect.width) * 2 - 1, -(y / rect.height) * 2 + 1);
    const delta = event.deltaMode === 1 ? event.deltaY * 16 : event.deltaY;
    this.controller.dolly(Math.exp(delta * 0.0012), ndc);
    this.invalidate();
  };

  private onDoubleClick = (event: MouseEvent) => {
    const [x, y] = this.localPosition(event);
    const hit = this.pick(x, y);
    if (hit) this.focusCell(hit[0], hit[1]);
    else this.fit();
  };

  private scheduleHover(x: number, y: number) {
    if (!this.callbacks.hover) return;
    window.clearTimeout(this.hoverTimer);
    this.hoverTimer = window.setTimeout(() => {
      const hit = this.pick(x, y);
      this.callbacks.hover?.(hit ? hit[0] : null, hit ? hit[1] : null);
    }, 60);
  }
}
