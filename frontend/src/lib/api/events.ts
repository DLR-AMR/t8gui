// Server-Sent Events from /api/events. The browser reconnects automatically after interruptions.

import type { LogLine, PipelineObject, SessionStatus } from './types';

export interface EventHandlers {
  log?: (line: LogLine) => void;
  session?: (status: SessionStatus) => void;
  busy?: (event: { busy: boolean; cmd: string }) => void;
  objects?: (objects: PipelineObject[]) => void;
  replay?: (event: { done: number; total: number; error?: string }) => void;
  connection?: (connected: boolean) => void;
}

export function connectEvents(handlers: EventHandlers): () => void {
  const source = new EventSource('/api/events', { withCredentials: true });
  const on = <T>(type: string, handler?: (data: T) => void) => {
    if (!handler) return;
    source.addEventListener(type, (event) => handler(JSON.parse((event as MessageEvent).data) as T));
  };
  on<LogLine>('log', handlers.log);
  on<SessionStatus>('session', handlers.session);
  on<{ busy: boolean; cmd: string }>('busy', handlers.busy);
  on<{ objects: PipelineObject[] }>('objects', handlers.objects && ((d) => handlers.objects!(d.objects)));
  on<{ done: number; total: number; error?: string }>('replay', handlers.replay);
  source.onopen = () => handlers.connection?.(true);
  source.onerror = () => handlers.connection?.(false);
  return () => source.close();
}
