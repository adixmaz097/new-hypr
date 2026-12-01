#!/usr/bin/env node
/**
 * HyprVector Engine — local development mock.
 *
 * Implements the REST surface the HyprVector Cloud proxy expects on
 * HYPRVECTOR_URL (default http://127.0.0.1:6333):
 *
 *   GET    /collections                        list collections
 *   PUT    /collections/:name                  create (384-dim Cosine)
 *   GET    /collections/:name                  collection info
 *   DELETE /collections/:name                  drop collection
 *   PUT    /collections/:name/points           upsert points (text or vector)
 *   POST   /collections/:name/points           upsert points (alias)
 *   POST   /collections/:name/points/scroll    scroll + metadata filters
 *   POST   /collections/:name/points/search    semantic search (text or vector)
 *   POST   /collections/:name/points/count     count points
 *   DELETE /collections/:name/points           delete points by id
 *
 * Plain "text" is embedded locally with a deterministic 384-dim hashing
 * embedder so the built-in embeddings flow works end-to-end in the demo.
 */

const http = require("http");

const PORT = Number(process.env.PORT || 6333);
const collections = new Map(); // name -> { name, size, distance, points: Map<id, {id, vector, payload, text}> }

function json(res, status, body) {
  const data = JSON.stringify(body);
  res.writeHead(status, { "content-type": "application/json" });
  res.end(data);
}

function ok(res, result) {
  json(res, 200, { result, time: 0.001, status: "ok" });
}

function err(res, status, message) {
  json(res, status, { status: { error: message }, time: 0.001 });
}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let data = "";
    req.on("data", (c) => {
      data += c;
      if (data.length > 8 * 1024 * 1024) reject(new Error("payload too large"));
    });
    req.on("end", () => resolve(data));
    req.on("error", reject);
  });
}

// Deterministic hashing embedder -> 384-dim unit vector (mock of built-in AI embeddings)
const DIM = 384;
function embed(text) {
  const v = new Float64Array(DIM);
  const tokens = String(text || "").toLowerCase().split(/[^a-z0-9]+/).filter(Boolean);
  for (const tok of tokens) {
    let h = 2166136261;
    for (let i = 0; i < tok.length; i++) {
      h ^= tok.charCodeAt(i);
      h = Math.imul(h, 16777619);
    }
    const idx = Math.abs(h) % DIM;
    v[idx] += 1;
    v[(idx + 7 + (tok.length % 11)) % DIM] += 0.5;
  }
  let norm = 0;
  for (let i = 0; i < DIM; i++) norm += v[i] * v[i];
  norm = Math.sqrt(norm) || 1;
  const out = new Array(DIM);
  for (let i = 0; i < DIM; i++) out[i] = v[i] / norm;
  return out;
}

function cosine(a, b) {
  let dot = 0;
  for (let i = 0; i < a.length; i++) dot += a[i] * b[i];
  return dot; // both unit-normalized
}

function toVector(point) {
  if (Array.isArray(point.vector)) return point.vector.map(Number);
  return embed(point.text || "");
}

function pointText(point) {
  return typeof point.text === "string" ? point.text : "";
}

// ---- Qdrant-style metadata filters: must / must_not / range ----
function matchCondition(p, cond) {
  if (!cond || typeof cond !== "object") return true;
  const payload = p.payload || {};
  if (cond.key !== undefined && cond.match !== undefined) {
    const val = payload[cond.key];
    return Array.isArray(val) ? val.includes(cond.match.value) : val === cond.match.value;
  }
  if (cond.key !== undefined && cond.range !== undefined) {
    const val = payload[cond.key];
    if (typeof val !== "number") return false;
    const r = cond.range;
    if (r.gt !== undefined && !(val > r.gt)) return false;
    if (r.gte !== undefined && !(val >= r.gte)) return false;
    if (r.lt !== undefined && !(val < r.lt)) return false;
    if (r.lte !== undefined && !(val <= r.lte)) return false;
    return true;
  }
  return true;
}

function matchesFilter(p, filter) {
  if (!filter) return true;
  const must = filter.must || [];
  const mustNot = filter.must_not || [];
  if (Array.isArray(must)) for (const c of must) if (!matchCondition(p, c)) return false;
  if (Array.isArray(mustNot)) for (const c of mustNot) if (matchCondition(p, c)) return false;
  return true;
}

function serializePoint(p, score) {
  const out = { id: p.id, version: 0, payload: { ...(p.payload || {}) } };
  if (p.text) out.payload.text = p.text;
  if (score !== undefined) out.score = score;
  return out;
}

const server = http.createServer(async (req, res) => {
  const url = new URL(req.url, `http://127.0.0.1:${PORT}`);
  const parts = url.pathname.split("/").filter(Boolean).map(decodeURIComponent);
  const method = req.method.toUpperCase();

  try {
    // GET /
    if (parts.length === 0) {
      return ok(res, { title: "HyprVector Engine", version: "1.0.0-dev" });
    }

    if (parts[0] !== "collections") return err(res, 404, "Not found");

    // GET /collections
    if (parts.length === 1 && method === "GET") {
      return ok(res, { collections: [...collections.keys()].map((name) => ({ name })) });
    }

    const name = parts[1];
    const col = collections.get(name);

    // PUT /collections/:name  (create)
    if (parts.length === 2 && method === "PUT") {
      const body = JSON.parse((await readBody(req)) || "{}");
      const size = (body.vectors && body.vectors.size) || 384;
      const distance = (body.vectors && body.vectors.distance) || "Cosine";
      if (collections.has(name)) return err(res, 409, `Collection "${name}" already exists`);
      collections.set(name, { name, size, distance, points: new Map() });
      return ok(res, true);
    }

    if (!col) return err(res, 404, `Collection "${name}" not found`);

    // GET /collections/:name
    if (parts.length === 2 && method === "GET") {
      return ok(res, {
        status: "green",
        config: { params: { vectors: { size: col.size, distance: col.distance } } },
        points_count: col.points.size,
        indexed_vectors_count: col.points.size,
        segments_count: 1,
      });
    }

    // DELETE /collections/:name
    if (parts.length === 2 && method === "DELETE") {
      collections.delete(name);
      return ok(res, true);
    }

    // /collections/:name/points...
    if (parts[2] === "points") {
      const sub = parts[3];

      // upsert: PUT|POST /collections/:name/points
      if (!sub && (method === "PUT" || method === "POST")) {
        const body = JSON.parse((await readBody(req)) || "{}");
        const pts = body.points || (body.batch && body.batch.points) || [];
        if (!Array.isArray(pts)) return err(res, 400, "body.points must be an array");
        const textIndex = [];
        for (const pt of pts) {
          const id = pt.id;
          const vector = toVector(pt);
          const text = pointText(pt);
          col.points.set(String(id), { id, vector, text, payload: pt.payload || {} });
          if (text) textIndex.push({ id: String(id), text });
        }
        // "Indexing" text so search-by-text works (engine does this internally).
        for (const t of textIndex) {
          const p = col.points.get(t.id);
          if (p) p.vector = embed(t.text);
        }
        return ok(res, { operation_id: 0, status: "completed" });
      }

      // scroll: POST /collections/:name/points/scroll
      if (sub === "scroll" && method === "POST") {
        const body = JSON.parse((await readBody(req)) || "{}");
        const limit = Math.min(Number(body.limit) || 10, 100);
        const all = [...col.points.values()].filter((p) => matchesFilter(p, body.filter));
        const page = all.slice(0, limit).map((p) => serializePoint(p));
        return ok(res, { points: page, next_page_token: null });
      }

      // search: POST /collections/:name/points/search
      if (sub === "search" && method === "POST") {
        const t0 = process.hrtime.bigint();
        const body = JSON.parse((await readBody(req)) || "{}");
        const qvec = Array.isArray(body.vector) ? body.vector.map(Number) : embed(body.text || body.query || "");
        const limit = Math.min(Number(body.limit) || 10, 100);
        const scored = [...col.points.values()]
          .filter((p) => matchesFilter(p, body.filter))
          .map((p) => ({ p, score: cosine(qvec, p.vector) }))
          .filter((x) => body.score_threshold === undefined || x.score >= body.score_threshold)
          .sort((a, b) => b.score - a.score)
          .slice(0, limit)
          .map((x) => serializePoint(x.p, Math.round(x.score * 10000) / 10000));
        const ms = Number(process.hrtime.bigint() - t0) / 1e6;
        res.setHeader("x-search-time-ms", ms.toFixed(3));
        return ok(res, scored);
      }

      // count: POST /collections/:name/points/count
      if (sub === "count" && method === "POST") {
        const body = JSON.parse((await readBody(req)) || "{}");
        const n = [...col.points.values()].filter((p) => matchesFilter(p, body.filter)).length;
        return ok(res, { count: n });
      }

      // delete: POST|DELETE /collections/:name/points
      if ((!sub && method === "DELETE") || (sub === "delete" && method === "POST")) {
        const body = JSON.parse((await readBody(req)) || "{}");
        const ids = body.points || body.ids || [];
        for (const id of ids) col.points.delete(String(id));
        return ok(res, { operation_id: 0, status: "completed" });
      }

      // get by id: POST /collections/:name/points  { ids }
      if (sub === "get" && method === "POST") {
        const body = JSON.parse((await readBody(req)) || "{}");
        const ids = (body.ids || []).map(String);
        return ok(res, ids.map((id) => col.points.get(id)).filter(Boolean).map((p) => serializePoint(p)));
      }
    }

    return err(res, 404, "Not found");
  } catch (e) {
    return err(res, 500, e.message || "internal error");
  }
});

server.listen(PORT, "0.0.0.0", () => {
  console.log(`HyprVector engine (dev mock) listening on http://0.0.0.0:${PORT}`);
});
