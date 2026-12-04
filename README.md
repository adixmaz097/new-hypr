# HyprVector Cloud

**The Backend Built for AI Agents & Apps.**

HyprVector Cloud is a Next.js (App Router, pure JavaScript + pure CSS3) web application for the HyprVector platform — a managed cloud vector database with **built-in Artificial Intelligence (AI) embeddings**.

## Products

| Product | Status | Description |
| --- | --- | --- |
| **HyprVector** | LIVE NOW | Managed vector database + built-in AI embeddings — one API link + one API key |
| **Managed Valkey** | COMING SOON | Ultra-fast in-memory key-value cache & agent session store (Redis-compatible) |

## Pages

- `/` — Homepage (hero, marquee, two-product platform, 6 core features, quickstart + benchmarks, INR/USD pricing)
- `/docs` — Developer docs (quickstart, auth, collections, upsert, semantic search, metadata filters, error codes)
- `/dashboard` — Cloud dashboard / operations center (API keys, collections, points explorer, live semantic search, insert point)
- `/privacy`, `/terms`, `/refund`, `/contact` — compliance & legal pages

## API (built into the app)

| Route | Description |
| --- | --- |
| `POST /api/keys/create` | Create / rotate an API key (`hv-sk-` + 32 hex), sets `hv_session` cookie |
| `GET /api/keys/me` | Current session user + key info |
| `POST /api/keys/revoke` | Revoke the current key |
| `/api/v1/[...path]` | Secure catch-all proxy to the HyprVector engine |

The proxy validates `Authorization: Bearer hv-sk-...`, enforces **per-user collection isolation** (`u{userId}_{name}` internally, stripped before returning), enforces the **vector limit** on upsert, tracks `vectorsUsed`, and applies an in-memory **60 req/min** rate limiter per key.

## Getting started

```bash
npm install
npm run dev          # app on http://localhost:3000
```

For the dashboard demo, run the local engine mock (Qdrant-shaped REST API with deterministic 384-dim built-in embeddings):

```bash
npm run mock-db      # engine on http://127.0.0.1:6333
```

### Environment

See `.env.example`:

```
HYPRVECTOR_URL=http://127.0.0.1:6333
HYPRVECTOR_INTERNAL_KEY=hv-internal-dev-key
```

## Stack

- Next.js 14 (App Router) — **pure JavaScript** (`.js` / `.jsx` only, no TypeScript)
- **pure CSS3** — custom properties, Flexbox/Grid, keyframe animations (`globals.css` + per-page CSS)
- Local JSON key store (`data/keys.json`) — session-cookie auth, ready for GitHub/Google OAuth
