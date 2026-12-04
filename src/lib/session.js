import crypto from "crypto";

/*
 * Session tokens: base64url(payload) + "." + base64url(HMAC-SHA256(payload))
 * payload = { uid, exp }. Signed with AUTH_SECRET (safe dev fallback).
 * Node.js built-in crypto only. src/middleware.js re-implements verify with
 * Web Crypto for the edge runtime using the identical format.
 */

export const SESSION_COOKIE = "hv_session";
export const SESSION_MAX_AGE = 60 * 60 * 24 * 30; // 30 days

const SECRET = process.env.AUTH_SECRET || "hv-dev-secret-change-me-in-production";

function b64url(buf) {
  return Buffer.from(buf).toString("base64url");
}

function hmac(payload) {
  return crypto.createHmac("sha256", SECRET).update(payload).digest();
}

export function signSession(userId, maxAgeSec = SESSION_MAX_AGE) {
  const payload = {
    uid: String(userId),
    exp: Math.floor(Date.now() / 1000) + maxAgeSec,
  };
  const body = b64url(JSON.stringify(payload));
  return `${body}.${b64url(hmac(body))}`;
}

export function verifySession(token) {
  try {
    const [body, sig] = String(token || "").split(".");
    if (!body || !sig) return null;
    const expected = hmac(body);
    const actual = Buffer.from(sig, "base64url");
    if (actual.length !== expected.length) return null;
    if (!crypto.timingSafeEqual(actual, expected)) return null;
    const payload = JSON.parse(Buffer.from(body, "base64url").toString("utf8"));
    if (!payload || !payload.uid || typeof payload.exp !== "number") return null;
    if (payload.exp < Math.floor(Date.now() / 1000)) return null;
    return payload;
  } catch {
    return null;
  }
}
