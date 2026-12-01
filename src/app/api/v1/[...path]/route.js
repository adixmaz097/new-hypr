import { NextResponse } from "next/server";
import { findUserByApiKey, addVectorsUsed } from "@/lib/keys-store";
import { checkRateLimit, RATE_LIMIT } from "@/lib/rate-limit";

export const dynamic = "force-dynamic";

const UPSTREAM = (process.env.HYPRVECTOR_URL || "http://127.0.0.1:6333").replace(/\/+$/, "");
const INTERNAL_KEY = process.env.HYPRVECTOR_INTERNAL_KEY || "hv-internal-dev-key";

const BEARER_RE = /^Bearer\s+(hv-sk-[0-9a-f]{32})$/i;

function apiError(status, code, message, extra) {
  return NextResponse.json({ error: code, message, ...(extra || {}) }, { status });
}

function countPoints(body) {
  if (!body || typeof body !== "object") return 0;
  if (Array.isArray(body.points)) return body.points.length;
  if (body.batch && Array.isArray(body.batch.points)) return body.batch.points.length;
  return 0;
}

async function handle(request, context) {
  const params = (context && context.params) || {};
  const segments = Array.isArray(params.path) ? params.path : [];

  // ---- 1. Validate "Authorization: Bearer hv-sk-..." ----
  const auth = request.headers.get("authorization") || "";
  const m = auth.match(BEARER_RE);
  if (!m) {
    return apiError(401, "unauthorized", "Missing or malformed Authorization header. Use: Authorization: Bearer hv-sk-...");
  }
  const user = findUserByApiKey(m[1]);
  if (!user) {
    return apiError(401, "unauthorized", "Invalid or revoked API key.");
  }

  // ---- 2. Per-key rate limiter (60 req/min) ----
  const rate = checkRateLimit(user.apiKey);
  if (!rate.ok) {
    const retryAfter = Math.max(1, Math.ceil(rate.retryAfterMs / 1000));
    return NextResponse.json(
      { error: "rate_limited", message: `Rate limit exceeded (${RATE_LIMIT.RATE_MAX} req/min). Retry in ${retryAfter}s.`, retryAfter },
      { status: 429, headers: { "Retry-After": String(retryAfter), "X-RateLimit-Limit": String(RATE_LIMIT.RATE_MAX) } }
    );
  }

  // ---- 3. Per-user collection isolation: u{userId}_{collectionName} ----
  const target = [...segments];
  const isCollections = target[0] === "collections";
  const prefix = `u${user.userId}_`;
  if (isCollections && target.length >= 2) {
    target[1] = prefix + target[1];
  }

  const qs = request.nextUrl.search || "";
  const url = `${UPSTREAM}/${target.map(encodeURIComponent).join("/")}${qs}`;

  // ---- 4. Body handling + vectorLimit enforcement on upsert ----
  const method = request.method.toUpperCase();
  let rawBody = null;
  if (!["GET", "HEAD", "DELETE"].includes(method)) {
    rawBody = await request.text();
  }

  const isUpsert =
    isCollections &&
    target.length === 3 &&
    target[2] === "points" &&
    (method === "PUT" || method === "POST");

  // 2MB payload cap
  if (rawBody !== null && rawBody.length > 2 * 1024 * 1024) {
    return apiError(413, "payload_too_large", "Request body exceeds the 2MB payload cap.");
  }

  let pointCount = 0;
  if (isUpsert && rawBody) {
    try {
      pointCount = countPoints(JSON.parse(rawBody));
    } catch {
      return apiError(400, "bad_request", "Request body must be valid JSON.");
    }
    if (pointCount > 0 && user.vectorsUsed + pointCount > user.vectorLimit) {
      return apiError(
        402,
        "vector_limit_exceeded",
        `Plan vector limit reached: ${user.vectorsUsed} / ${user.vectorLimit}. Upgrade your plan to add more vectors.`,
        { vectorsUsed: user.vectorsUsed, vectorLimit: user.vectorLimit }
      );
    }
  }

  // ---- 5. Forward to the engine ----
  let upstreamRes;
  try {
    upstreamRes = await fetch(url, {
      method,
      headers: {
        "api-key": INTERNAL_KEY,
        accept: "application/json",
        ...(rawBody !== null ? { "content-type": "application/json" } : {}),
      },
      body: rawBody !== null ? rawBody : undefined,
      cache: "no-store",
    });
  } catch {
    return apiError(502, "upstream_unavailable", "The HyprVector engine is unreachable. Please try again shortly.");
  }

  const text = await upstreamRes.text();

  // ---- 6. Track vectorsUsed after a successful upsert ----
  if (upstreamRes.ok && isUpsert && pointCount > 0) {
    addVectorsUsed(user.userId, pointCount);
  }

  // ---- 7. Isolate + scrub collection names ----
  // On the collection list endpoint, show ONLY this user's collections
  // (strip the u{userId}_ prefix). Everywhere else, scrub the prefix from
  // any collection name echoed back in the payload.
  let outText = text;
  if (isCollections && target.length === 1 && method === "GET" && upstreamRes.ok) {
    try {
      const doc = JSON.parse(text);
      const list = doc?.result?.collections;
      if (Array.isArray(list)) {
        doc.result.collections = list
          .filter((c) => typeof c.name === "string" && c.name.startsWith(prefix))
          .map((c) => ({ ...c, name: c.name.slice(prefix.length) }));
      }
      outText = JSON.stringify(doc);
    } catch {
      /* fall through to plain scrub */
    }
  }
  outText = outText.split(prefix).join("");

  return new NextResponse(outText, {
    status: upstreamRes.status,
    headers: {
      "content-type": upstreamRes.headers.get("content-type") || "application/json",
      "x-ratelimit-remaining": String(rate.remaining ?? 0),
    },
  });
}

export async function GET(request, context) {
  return handle(request, context);
}
export async function POST(request, context) {
  return handle(request, context);
}
export async function PUT(request, context) {
  return handle(request, context);
}
export async function PATCH(request, context) {
  return handle(request, context);
}
export async function DELETE(request, context) {
  return handle(request, context);
}
