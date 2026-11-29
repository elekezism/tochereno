import type { Action } from './plan';

export class AssistantError extends Error {}

/** Runs on the office PC through a Cloudflare Tunnel (assistant/server/start_pc.ps1). */
export const DEFAULT_ASSISTANT_URL = 'https://assistant.tochereno.com';

/** The address the app should use: the one saved in Settings, else the default. */
export const assistantUrlOf = (saved?: string) => saved?.trim() || DEFAULT_ASSISTANT_URL;

/** "HOW MUCH BELINDA OWE ME" → "how much belinda owe me": the model reads normal case better,
 *  and the app matches names without caring about case. */
export function calmCaps(message: string): string {
  const letters = message.replace(/[^\p{L}]/gu, '');
  const upper = letters.replace(/[^\p{Lu}]/gu, '').length;
  return letters.length >= 4 && upper / letters.length > 0.7 ? message.toLowerCase() : message;
}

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
      body: JSON.stringify({ message: calmCaps(message).slice(0, 600) }),
      signal: ctrl.signal,
    });
    if (!res.ok) {
      if (res.status === 503) throw new AssistantError('The assistant is still starting up. Try again in a minute.');
      // Cloudflare answers 502/530 when the tunnel or the server on the PC isn't running.
      if (res.status === 502 || res.status === 530) throw new AssistantError('The assistant’s PC is off or the assistant isn’t running on it. Turn the PC on (it starts by itself) and try again.');
      throw new AssistantError(`The assistant answered with an error (${res.status}).`);
    }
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
