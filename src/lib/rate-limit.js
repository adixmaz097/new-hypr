// In-memory sliding-window rate limiter: RATE_MAX requests per RATE_WINDOW_MS per key.
const RATE_WINDOW_MS = 60 * 1000;
const RATE_MAX = 60;

const buckets = new Map();

export function checkRateLimit(key) {
  const now = Date.now();
  let hits = buckets.get(key) || [];
  hits = hits.filter((t) => now - t < RATE_WINDOW_MS);
  if (hits.length >= RATE_MAX) {
    buckets.set(key, hits);
    return { ok: false, retryAfterMs: RATE_WINDOW_MS - (now - hits[0]) };
  }
  hits.push(now);
  buckets.set(key, hits);
  // Opportunistic cleanup so the map cannot grow without bound.
  if (buckets.size > 10000) {
    for (const [k, v] of buckets) {
      if (!v.length || now - v[v.length - 1] > RATE_WINDOW_MS) buckets.delete(k);
    }
  }
  return { ok: true, remaining: RATE_MAX - hits.length };
}

export const RATE_LIMIT = { RATE_MAX, RATE_WINDOW_MS };
