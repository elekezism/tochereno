import type { Action } from './plan';

export class AssistantError extends Error {}

/** Sends one message to the assistant API (assistant/server/app.py). Free hosting
 *  sleeps when idle, so the first call can take up to a minute while it wakes. */
export async function askAssistant(baseUrl: string, message: string, timeoutMs = 90000): Promise<Action[]> {
  const url = baseUrl.replace(/\/+$/, '') + '/parse';
  const ctrl = new AbortController();
  const timer = setTimeout(() => ctrl.abort(), timeoutMs);
  try {
    const res = await fetch(url, {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ message: message.slice(0, 600) }),
      signal: ctrl.signal,
    });
    if (!res.ok) throw new AssistantError(res.status === 503 ? 'The assistant is still starting up. Try again in a minute.' : `The assistant answered with an error (${res.status}).`);
    const data = (await res.json()) as { actions?: unknown };
    const actions = Array.isArray(data.actions) ? data.actions.filter((a): a is Action => !!a && typeof a === 'object' && typeof (a as Action).type === 'string') : [];
    return actions.length ? actions : [{ type: 'unknown' }];
  } catch (e) {
    if (e instanceof AssistantError) throw e;
    if ((e as Error).name === 'AbortError') throw new AssistantError('The assistant took too long to answer. It may be waking up; try again.');
    throw new AssistantError('Could not reach the assistant. Check the address in Settings → Assistant.');
  } finally {
    clearTimeout(timer);
  }
}

export async function pingAssistant(baseUrl: string): Promise<{ ok: boolean; model?: string }> {
  const res = await fetch(baseUrl.replace(/\/+$/, '') + '/', { method: 'GET' });
  if (!res.ok) throw new AssistantError(`Server answered ${res.status}`);
  return (await res.json()) as { ok: boolean; model?: string };
}
