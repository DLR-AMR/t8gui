// Thin client for the t8gui server API. Authentication is a cookie set by the server when the URL with the
// token is opened; mutating requests carry the X-T8GUI header the server requires against CSRF.

import type { ElementDetails, Listing, PipelineObject, Sniff, Sources, Status, LogLine } from './types';

export class ApiError extends Error {
  constructor(
    message: string,
    readonly status = 200,
  ) {
    super(message);
  }
}

type Listener = () => void;
const unauthorizedListeners = new Set<Listener>();

/** Called whenever the server answers 401 (the page was opened without the token). */
export function onUnauthorized(listener: Listener): () => void {
  unauthorizedListeners.add(listener);
  return () => unauthorizedListeners.delete(listener);
}

async function request<T>(method: string, path: string, body?: unknown): Promise<T> {
  const headers: Record<string, string> = {};
  if (method !== 'GET') headers['X-T8GUI'] = '1';
  if (body !== undefined && !(body instanceof FormData)) headers['Content-Type'] = 'application/json';
  const response = await fetch(path, {
    method,
    headers,
    credentials: 'same-origin',
    body: body === undefined ? undefined : body instanceof FormData ? body : JSON.stringify(body),
  });
  if (response.status === 401) unauthorizedListeners.forEach((l) => l());
  let reply: { ok: boolean; result?: T; error?: string };
  try {
    reply = await response.json();
  } catch {
    throw new ApiError(`HTTP ${response.status}`, response.status);
  }
  if (!reply.ok) throw new ApiError(reply.error ?? `HTTP ${response.status}`, response.status);
  return reply.result as T;
}

export const api = {
  status: () => request<Status>('GET', '/api/status'),
  sources: () => request<Sources>('GET', '/api/sources'),
  logs: () => request<LogLine[]>('GET', '/api/logs'),
  objects: () => request<PipelineObject[]>('GET', '/api/objects'),

  start: (np: number, replay = true) => request<Status>('POST', '/api/session/start', { np, replay }),
  stop: () => request<Status>('POST', '/api/session/stop'),
  kill: () => request<unknown>('POST', '/api/session/kill'),

  command: <T = unknown>(cmd: string, args: Record<string, unknown> = {}) =>
    request<T>('POST', '/api/command', { cmd, args }),

  element: (id: number, element: number) => api.command<ElementDetails>('object.element', { id, element }),

  /** The mesh payload of an object, or with \a rank the view of that process (its elements and ghosts); \a curved adds
   * the middle of each edge. */
  async mesh(id: number, rank: number | null = null, curved = false): Promise<ArrayBuffer> {
    const query = new URLSearchParams();
    if (rank !== null) query.set('rank', String(rank));
    if (curved) query.set('curved', '1');
    const search = query.toString();
    const response = await fetch(`/api/objects/${id}/mesh${search ? `?${search}` : ''}`, { credentials: 'same-origin' });
    if (!response.ok) {
      let message = `HTTP ${response.status}`;
      try {
        message = (await response.json()).error ?? message;
      } catch {
        /* binary or empty body */
      }
      throw new ApiError(message, response.status);
    }
    return response.arrayBuffer();
  },

  locations: () => request<Status['server']['locations']>('GET', '/api/fs/locations'),
  list: (path: string) => request<Listing>('GET', `/api/fs/list?path=${encodeURIComponent(path)}`),
  sniff: (path: string) => request<Sniff>('GET', `/api/fs/sniff?path=${encodeURIComponent(path)}`),
  upload(file: File, brep?: File) {
    const form = new FormData();
    form.append('file', file, file.name);
    if (brep) form.append('brep', brep, brep.name);
    return request<{ path: string; sniff: Sniff }>('POST', '/api/fs/upload', form);
  },
  downloadUrl: (path: string) => `/api/fs/download?path=${encodeURIComponent(path)}`,
  /** Download of a report's archive (a crash report's, or one from report()). */
  reportUrl: (archive: string) => `/api/reports/${encodeURIComponent((archive.split('/').pop() ?? '').replace(/\.tar\.gz$/, ''))}`,
  /** Where reports go: a new issue of t8gui on GitHub, from the bug report template. */
  issueUrl: 'https://github.com/DLR-AMR/t8gui/issues/new?template=bug_report.yml',
  /** Write a report about a problem that did not crash the worker. */
  report(description: string, screenshot: Blob | null) {
    const form = new FormData();
    form.append('description', description);
    if (screenshot) form.append('screenshot', screenshot, 'screenshot.png');
    return request<{ path: string; archive: string }>('POST', '/api/report', form);
  },

  state: () => request<{ format: string; version: number; journal: unknown[] }>('GET', '/api/state'),
  setState: (state: unknown) => request<Status>('PUT', '/api/state', state),
};
