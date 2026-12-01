import "./docs.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";
import CodeTabs from "@/components/CodeTabs";
import CopyButton from "@/components/CopyButton";

export const metadata = {
  title: "Docs",
  description:
    "HyprVector API documentation — quickstart, authentication, collections, upsert, semantic search, metadata filters and error codes.",
};

const BASE_URL = "https://api.hyprvector.com/v1";

const QUICKSTART = {
  python: `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# Upsert plain text — embeddings are generated for you
requests.put(f"{BASE}/collections/docs/points", headers=HEADERS,
    json={"points": [{"id": 1, "text": "HyprVector embeds text natively"}]})

# Search with plain text — zero external embedder
res = requests.post(f"{BASE}/collections/docs/points/search", headers=HEADERS,
    json={"text": "how does embedding work?", "limit": 3})
print(res.json())`,
  javascript: `const BASE = "https://api.hyprvector.com/v1";
const HEADERS = {
  "Authorization": "Bearer hv_your_api_key",
  "Content-Type": "application/json"
};

// Upsert plain text — embeddings are generated for you
await fetch(\`\${BASE}/collections/docs/points\`, {
  method: "PUT",
  headers: HEADERS,
  body: JSON.stringify({
    points: [{ id: 1, text: "HyprVector embeds text natively" }]
  })
});

// Search with plain text — zero external embedder
const res = await fetch(\`\${BASE}/collections/docs/points/search\`, {
  method: "POST",
  headers: HEADERS,
  body: JSON.stringify({ text: "how does embedding work?", limit: 3 })
});
console.log(await res.json());`,
  curl: `# Upsert plain text — embeddings are generated for you
curl -X PUT https://api.hyprvector.com/v1/collections/docs/points \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{"points": [{"id": 1, "text": "HyprVector embeds text natively"}]}'

# Search with plain text — zero external embedder
curl -X POST https://api.hyprvector.com/v1/collections/docs/points/search \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{"text": "how does embedding work?", "limit": 3}'`,
};

const AUTH = {
  python: `import requests

HEADERS = {
    "Authorization": "Bearer hv_sk_live_1a2b3c...32hexchars"
}
res = requests.get("https://api.hyprvector.com/v1/collections", headers=HEADERS)
print(res.status_code)  # 200 on success, 401 on invalid key`,
  javascript: `const res = await fetch("https://api.hyprvector.com/v1/collections", {
  headers: { "Authorization": "Bearer hv_sk_live_1a2b3c...32hexchars" }
});
console.log(res.status); // 200 on success, 401 on invalid key`,
  curl: `curl https://api.hyprvector.com/v1/collections \\
  -H "Authorization: Bearer hv_sk_live_1a2b3c...32hexchars"`,
};

const CREATE_COLLECTION = {
  python: `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# 384-dim Cosine collection (matches built-in embeddings)
res = requests.put(f"{BASE}/collections/docs", headers=HEADERS, json={
    "vectors": {"size": 384, "distance": "Cosine"}
})
print(res.json())  # {"result": true, ...}`,
  javascript: `const res = await fetch("https://api.hyprvector.com/v1/collections/docs", {
  method: "PUT",
  headers: {
    "Authorization": "Bearer hv_your_api_key",
    "Content-Type": "application/json"
  },
  body: JSON.stringify({ vectors: { size: 384, distance: "Cosine" } })
});
console.log(await res.json()); // { result: true, ... }`,
  curl: `curl -X PUT https://api.hyprvector.com/v1/collections/docs \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{"vectors": {"size": 384, "distance": "Cosine"}}'`,
};

const UPSERT = {
  python: `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# Plain text upsert — built-in embeddings generate the 384-dim vector
requests.put(f"{BASE}/collections/docs/points", headers=HEADERS, json={
    "points": [
        {"id": 1, "text": "HyprVector stores vectors and embeds text",
         "payload": {"source": "guide", "page": 3}},
        {"id": 2, "text": "Managed Valkey is an in-memory cache",
         "payload": {"source": "blog", "page": 1}}
    ]
})

# Raw vector upsert — bring your own 384-dim vector if you have one
requests.put(f"{BASE}/collections/docs/points", headers=HEADERS, json={
    "points": [{"id": 3, "vector": [0.012, -0.043, "... 384 floats"],
                "payload": {"source": "custom"}}]
})`,
  javascript: `// Plain text upsert — built-in embeddings generate the 384-dim vector
await fetch("https://api.hyprvector.com/v1/collections/docs/points", {
  method: "PUT",
  headers: {
    "Authorization": "Bearer hv_your_api_key",
    "Content-Type": "application/json"
  },
  body: JSON.stringify({
    points: [
      { id: 1, text: "HyprVector stores vectors and embeds text",
        payload: { source: "guide", page: 3 } },
      { id: 2, text: "Managed Valkey is an in-memory cache",
        payload: { source: "blog", page: 1 } }
    ]
  })
});`,
  curl: `curl -X PUT https://api.hyprvector.com/v1/collections/docs/points \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{
    "points": [
      {"id": 1, "text": "HyprVector stores vectors and embeds text",
       "payload": {"source": "guide", "page": 3}},
      {"id": 2, "text": "Managed Valkey is an in-memory cache",
       "payload": {"source": "blog", "page": 1}}
    ]
  }'`,
};

const SEARCH = {
  python: `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# Search with plain text — the engine embeds the query for you
res = requests.post(f"{BASE}/collections/docs/points/search", headers=HEADERS, json={
    "text": "how do I store embeddings?",
    "limit": 5
})
for hit in res.json()["result"]:
    print(round(hit["score"], 3), hit["payload"].get("text"))

# Raw-vector query works too
requests.post(f"{BASE}/collections/docs/points/search", headers=HEADERS, json={
    "vector": [0.012, -0.043, "... 384 floats"], "limit": 5
})`,
  javascript: `// Search with plain text — the engine embeds the query for you
const res = await fetch("https://api.hyprvector.com/v1/collections/docs/points/search", {
  method: "POST",
  headers: {
    "Authorization": "Bearer hv_your_api_key",
    "Content-Type": "application/json"
  },
  body: JSON.stringify({ text: "how do I store embeddings?", limit: 5 })
});
const { result } = await res.json();
for (const hit of result) console.log(hit.score, hit.payload.text);`,
  curl: `curl -X POST https://api.hyprvector.com/v1/collections/docs/points/search \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{"text": "how do I store embeddings?", "limit": 5}'`,
};

const FILTERS = {
  python: `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# must + must_not + range — combined into one query
res = requests.post(f"{BASE}/collections/docs/points/search", headers=HEADERS, json={
    "text": "pricing and limits",
    "limit": 5,
    "filter": {
        "must": [
            {"key": "source", "match": {"value": "guide"}},
            {"key": "page", "range": {"gte": 2, "lte": 40}}
        ],
        "must_not": [
            {"key": "archived", "match": {"value": True}}
        ]
    }
})
print(res.json())`,
  javascript: `const res = await fetch("https://api.hyprvector.com/v1/collections/docs/points/search", {
  method: "POST",
  headers: {
    "Authorization": "Bearer hv_your_api_key",
    "Content-Type": "application/json"
  },
  body: JSON.stringify({
    text: "pricing and limits",
    limit: 5,
    filter: {
      must: [
        { key: "source", match: { value: "guide" } },
        { key: "page", range: { gte: 2, lte: 40 } }
      ],
      must_not: [
        { key: "archived", match: { value: true } }
      ]
    }
  })
});
console.log(await res.json());`,
  curl: `curl -X POST https://api.hyprvector.com/v1/collections/docs/points/search \\
  -H "Authorization: Bearer hv_your_api_key" \\
  -H "Content-Type: application/json" \\
  -d '{
    "text": "pricing and limits",
    "limit": 5,
    "filter": {
      "must": [
        {"key": "source", "match": {"value": "guide"}},
        {"key": "page", "range": {"gte": 2, "lte": 40}}
      ],
      "must_not": [{"key": "archived", "match": {"value": true}}]
    }
  }'`,
};

const SIDEBAR = [
  { id: "quickstart", label: "Quickstart" },
  { id: "authentication", label: "Authentication" },
  { id: "collections", label: "Collections" },
  { id: "upsert", label: "Upsert Text / Vectors" },
  { id: "search", label: "Semantic Search" },
  { id: "filters", label: "Metadata Filters" },
  { id: "errors", label: "Error Codes" },
];

const ERRORS = [
  ["400", "bad_request", "Malformed JSON or missing required fields."],
  ["401", "unauthorized", "Missing, malformed or revoked API key."],
  ["402", "vector_limit_exceeded", "Plan vector limit reached — upgrade to add more vectors."],
  ["404", "collection_not_found", "The collection name does not exist in your namespace."],
  ["413", "payload_too_large", "Request body exceeds the 2MB payload cap."],
  ["422", "invalid_request", "Vector dimension mismatch or invalid filter expression."],
  ["429", "rate_limited", "More than 60 requests in one minute — see the Retry-After header."],
  ["500", "internal_error", "Unexpected engine error — retry with backoff."],
  ["502", "upstream_unavailable", "Engine temporarily unreachable — retry shortly."],
];

export default function DocsPage() {
  return (
    <>
      <Navbar />
      <div className="container docs-wrap">
        {/* ---------- sidebar ---------- */}
        <aside className="docs-sidebar">
          <div className="docs-side-title">Getting Started</div>
          {SIDEBAR.slice(0, 3).map((s) => (
            <a key={s.id} className="docs-side-link" href={`#${s.id}`}>
              {s.label}
            </a>
          ))}
          <div className="docs-side-title">API Reference</div>
          {SIDEBAR.slice(3).map((s) => (
            <a key={s.id} className="docs-side-link" href={`#${s.id}`}>
              {s.label}
            </a>
          ))}
        </aside>

        {/* ---------- content ---------- */}
        <main className="docs-content">
          <span className="badge badge-live docs-hero-badge">
            <span className="badge-dot" />
            API v1 · Live Now
          </span>
          <h1 className="docs-title">
            HyprVector <span className="grad-text">API Docs</span>
          </h1>
          <p className="docs-lead">
            Everything runs through one REST endpoint with one Bearer key. Upsert plain text,
            search with plain text — embeddings are built in, no external embedding API needed.
          </p>

          {/* Quickstart */}
          <section className="docs-section" id="quickstart">
            <h2 className="docs-h2">Quickstart</h2>
            <p className="docs-p">
              All requests go to a single base URL — OpenRouter-style simplicity. Grab your key
              from the <a href="/dashboard" style={{ color: "var(--accent)" }}>Dashboard</a> and
              you are ready in under a minute.
            </p>

            <div className="base-url-box">
              <div>
                <div className="base-url-label">Base URL</div>
                <div className="base-url-value">{BASE_URL}</div>
              </div>
              <CopyButton text={BASE_URL} label="Copy URL" />
            </div>

            <div className="step-row">
              <div className="step-num">1</div>
              <div className="step-body">
                <h4>Get your API key</h4>
                <p>
                  Create a free key in the dashboard — it looks like{" "}
                  <code>hv-sk-</code> followed by 32 hex characters.
                </p>
              </div>
            </div>
            <div className="step-row">
              <div className="step-num">2</div>
              <div className="step-body">
                <h4>Create a collection</h4>
                <p>
                  A collection holds your points. Use 384 dimensions and Cosine distance to match
                  the built-in embeddings.
                </p>
              </div>
            </div>
            <div className="step-row">
              <div className="step-num">3</div>
              <div className="step-body">
                <h4>Upsert text and search</h4>
                <p>
                  Send plain <code>text</code> — vectors are generated automatically in ~3.25ms.
                </p>
              </div>
            </div>

            <div className="docs-code">
              <CodeTabs tabs={QUICKSTART} title="quickstart" />
            </div>
          </section>

          {/* Authentication */}
          <section className="docs-section" id="authentication">
            <h2 className="docs-h2">Authentication</h2>
            <p className="docs-p">
              Every request must include an <code>Authorization: Bearer &lt;api-key&gt;</code>{" "}
              header. Keys are checked in constant time and can be revoked instantly from the
              dashboard. A missing or invalid key returns <code>401</code>.
            </p>
            <div className="docs-code">
              <CodeTabs tabs={AUTH} title="auth header" />
            </div>
            <div className="docs-callout">
              <strong>Namespace isolation —</strong> every key sees only its own collections.
              Collection names are scoped per account automatically, so two users can both use
              &quot;docs&quot; without ever colliding.
            </div>
          </section>

          {/* Collections */}
          <section className="docs-section" id="collections">
            <h2 className="docs-h2">Collections</h2>
            <p className="docs-p">
              Collections are created with a vector size and distance metric. For the built-in AI
              embeddings, always use <code>384</code> dimensions and <code>Cosine</code> distance.
              Collections + 1 API Link + 1 API Key — that&apos;s the whole model.
            </p>
            <div className="docs-code">
              <CodeTabs tabs={CREATE_COLLECTION} title="PUT /collections/{name}" />
            </div>
            <ul style={{ marginTop: 18 }}>
              <li className="docs-li">
                <span>
                  <code>GET /collections</code> — list all collections in your namespace.
                </span>
              </li>
              <li className="docs-li">
                <span>
                  <code>GET /collections/{"{name}"}</code> — collection info and point count.
                </span>
              </li>
              <li className="docs-li">
                <span>
                  <code>DELETE /collections/{"{name}"}</code> — permanently drop a collection.
                </span>
              </li>
            </ul>
          </section>

          {/* Upsert */}
          <section className="docs-section" id="upsert">
            <h2 className="docs-h2">Upsert Text / Vectors</h2>
            <p className="docs-p">
              Send plain <code>text</code> and the engine generates a 384-dim embedding in ~3.25ms
              — no external embedding API needed. Already have vectors? Send a raw{" "}
              <code>vector</code> array instead. Attach anything you want to filter on via{" "}
              <code>payload</code>.
            </p>
            <div className="docs-code">
              <CodeTabs tabs={UPSERT} title="PUT /collections/{name}/points" />
            </div>
            <p className="resp-note">
              Payload cap is 2MB per request (413 beyond that). Free plan includes 25,000 vectors.
            </p>
          </section>

          {/* Search */}
          <section className="docs-section" id="search">
            <h2 className="docs-h2">Semantic Search</h2>
            <p className="docs-p">
              Query with plain <code>text</code> — it is embedded with the same model used at
              upsert time, so nothing can drift out of sync. Results come back ranked by Cosine
              similarity, typically in under 20ms.
            </p>
            <div className="docs-code">
              <CodeTabs tabs={SEARCH} title="POST /collections/{name}/points/search" />
            </div>
            <div className="docs-code">
              <CodeTabs
                tabs={{
                  json: `{
  "result": [
    { "id": 1, "score": 0.9134,
      "payload": { "text": "HyprVector stores vectors and embeds text",
                   "source": "guide", "page": 3 } },
    { "id": 2, "score": 0.7712,
      "payload": { "text": "Managed Valkey is an in-memory cache",
                   "source": "blog", "page": 1 } }
  ]
}`,
                }}
                title="response"
              />
            </div>
          </section>

          {/* Filters */}
          <section className="docs-section" id="filters">
            <h2 className="docs-h2">Metadata Filters</h2>
            <p className="docs-p">
              Narrow results with JSON filters: <code>must</code> (all must match),{" "}
              <code>must_not</code> (none may match) and <code>range</code> (numeric bounds:{" "}
              <code>gt</code>, <code>gte</code>, <code>lt</code>, <code>lte</code>). Combine them
              freely with a semantic query.
            </p>
            <div className="docs-code">
              <CodeTabs tabs={FILTERS} title="search + filter" />
            </div>
          </section>

          {/* Errors */}
          <section className="docs-section" id="errors">
            <h2 className="docs-h2">Error Codes</h2>
            <p className="docs-p">
              Errors return JSON: <code>{`{ "error": "code", "message": "..." }`}</code>. Use the
              HTTP status to branch, the <code>error</code> code to react.
            </p>
            <table className="docs-table">
              <thead>
                <tr>
                  <th>Status</th>
                  <th>Code</th>
                  <th>Meaning</th>
                </tr>
              </thead>
              <tbody>
                {ERRORS.map(([s, c, m]) => (
                  <tr key={c}>
                    <td className="code-cell">{s}</td>
                    <td className="code-cell">{c}</td>
                    <td>{m}</td>
                  </tr>
                ))}
              </tbody>
            </table>
          </section>
        </main>
      </div>
      <Footer />
    </>
  );
}
