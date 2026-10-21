// Promise interface to the mesh Web Worker.

import type { BuildResult, LoadResult } from './mesh.worker';

type Pending = { resolve: (value: unknown) => void; reject: (error: Error) => void };

export class MeshWorkerClient {
  private readonly worker = new Worker(new URL('./mesh.worker.ts', import.meta.url), { type: 'module' });
  private readonly pending = new Map<number, Pending>();
  private nextRequest = 1;
  private nextKey = 1;

  constructor() {
    this.worker.onmessage = (event: MessageEvent<{ request: number; result?: unknown; error?: string }>) => {
      const entry = this.pending.get(event.data.request);
      if (!entry) return;
      this.pending.delete(event.data.request);
      if (event.data.error) entry.reject(new Error(event.data.error));
      else entry.resolve(event.data.result);
    };
  }

  private call<T>(message: Record<string, unknown>, transfer: Transferable[] = []): Promise<T> {
    const request = this.nextRequest++;
    return new Promise<T>((resolve, reject) => {
      this.pending.set(request, { resolve: resolve as (v: unknown) => void, reject });
      this.worker.postMessage({ ...message, request }, transfer);
    });
  }

  /** Hand a copy of a mesh payload to the worker. Returns the key of the mesh and its adjacency. */
  async load(buffer: ArrayBuffer): Promise<{ key: number; info: LoadResult }> {
    const key = this.nextKey++;
    const copy = buffer.slice(0);
    const info = await this.call<LoadResult>({ type: 'load', key, buffer: copy }, [copy]);
    return { key, info };
  }

  build(key: number, options: { mask?: Uint8Array; shrink: number; wireframe: boolean; points: boolean; vectors?: string }): Promise<BuildResult> {
    const mask = options.mask ? options.mask.slice() : undefined;
    return this.call<BuildResult>({ type: 'build', key, ...options, mask }, mask ? [mask.buffer] : []);
  }

  dispose(key: number) {
    this.worker.postMessage({ type: 'dispose', key });
  }

  terminate() {
    this.worker.terminate();
  }
}
