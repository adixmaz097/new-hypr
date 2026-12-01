import { NextResponse } from "next/server";
import { SESSION_COOKIE, verifySession } from "@/lib/session";
import { findUserById, findKeyByRaw, touchKey, publicKeyMeta } from "@/lib/authStore";
import { checkRateLimit, RATE_LIMIT } from "@/lib/rate-limit";

/*
 * Authorization helpers for API routes (Node runtime).
 *  - requireSession(request)  -> { user } | { error: 401 Response }
 *  - requireApiKey(request)   -> { user, keyRecord, rate } | { error: 401/429 Response }
 *  - scopeCollectionName(userId, colName) -> "u{userId}_{colName}" | null
 */

function apiError(status, code, message, extra) {
  return NextResponse.json({ error: code, message, ...(extra || {}) }, { status });
}

export async function requireSession(request) {
  const token = request.cookies.get(SESSION_COOKIE)?.value;
  const payload = token ? verifySession(token) : null;
  const user = payload ? findUserById(payload.uid) : null;
  if (!user) {
    return {
      error: apiError(401, "unauthorized", "Sign in required. No active session."),
    };
  }
  return { user };
}

export async function requireApiKey(request) {
  const auth = request.headers.get("authorization") || "";
  const m = auth.match(/^Bearer\s+(hv-sk-[0-9a-f]{16,96})$/i);
  if (!m) {
    return {
      error: apiError(
        401,
        "unauthorized",
        "Missing or malformed Authorization header. Use: Authorization: Bearer hv-sk-..."
      ),
    };
  }

  const keyRecord = findKeyByRaw(m[1]);
  if (!keyRecord || !keyRecord.active) {
    return { error: apiError(401, "unauthorized", "Invalid or revoked API key.") };
  }

  const user = findUserById(keyRecord.userId);
  if (!user) {
    return { error: apiError(401, "unauthorized", "Invalid or revoked API key.") };
  }

  // 60 req/min per key
  const rate = checkRateLimit(`k:${keyRecord.id}`);
  if (!rate.ok) {
    const retryAfter = Math.max(1, Math.ceil(rate.retryAfterMs / 1000));
    return {
      error: NextResponse.json(
        {
          error: "rate_limited",
          message: `Rate limit exceeded (${RATE_LIMIT.RATE_MAX} req/min). Retry in ${retryAfter}s.`,
          retryAfter,
        },
        {
          status: 429,
          headers: {
            "Retry-After": String(retryAfter),
            "X-RateLimit-Limit": String(RATE_LIMIT.RATE_MAX),
          },
        }
      ),
    };
  }

  touchKey(keyRecord.id);
  return { user, keyRecord: publicKeyMeta(keyRecord), rate };
}

/* Strict collection-name validation + per-user namespace prefix. */
export function scopeCollectionName(userId, colName) {
  const name = String(colName || "");
  if (!/^[a-zA-Z0-9_-]{1,64}$/.test(name)) return null;
  return `u${userId}_${name}`;
}
