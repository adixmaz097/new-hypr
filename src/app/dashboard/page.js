"use client";

import { useCallback, useEffect, useMemo, useRef, useState } from "react";
import "./dashboard.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";
import CopyButton from "@/components/CopyButton";
import CodeHighlight from "@/components/CodeHighlight";

/* ---------------- helpers ---------------- */

async function api(path, opts = {}) {
  const res = await fetch(path, {
    ...opts,
    headers: {
      ...(opts.body ? { "Content-Type": "application/json" } : {}),
      ...(opts.headers || {}),
    },
    cache: "no-store",
  });
  let data = null;
  try {
    data = await res.json();
  } catch {
    data = null;
  }
  return { ok: res.ok, status: res.status, data };
}

function Modal({ title, desc, onClose, children, footer }) {
  return (
    <div className="modal-overlay" onClick={onClose}>
      <div className="modal" onClick={(e) => e.stopPropagation()} role="dialog" aria-modal="true">
        <div style={{ display: "flex", justifyContent: "space-between", alignItems: "flex-start", gap: 12 }}>
          <div>
            <h3>{title}</h3>
            {desc ? <p className="modal-desc">{desc}</p> : null}
          </div>
          <button className="copy-btn" onClick={onClose} aria-label="Close modal" type="button">
            ✕
          </button>
        </div>
        {children}
        {footer ? <div className="modal-actions">{footer}</div> : null}
      </div>
    </div>
  );
}

/* ---------------- page ---------------- */

export default function DashboardPage() {
  const [loading, setLoading] = useState(true);
  const [user, setUser] = useState(null);
  const [email, setEmail] = useState("");
  const [authBusy, setAuthBusy] = useState(false);

  const [collections, setCollections] = useState([]);
  const [selected, setSelected] = useState("");
  const [points, setPoints] = useState([]);
  const [engineStatus, setEngineStatus] = useState("ok");

  const [modal, setModal] = useState(null); // connect | createCollection | deleteCollection | insert
  const [toast, setToast] = useState(null);

  const [searchQ, setSearchQ] = useState("");
  const [searchResults, setSearchResults] = useState([]);
  const [searchMs, setSearchMs] = useState(null);
  const [searchBusy, setSearchBusy] = useState(false);

  const [newColl, setNewColl] = useState("");
  const [insertForm, setInsertForm] = useState({ id: "", text: "", payload: '{\n  "source": "manual"\n}' });

  const toastTimer = useRef(null);

  const showToast = useCallback((msg, kind = "ok") => {
    setToast({ msg, kind });
    clearTimeout(toastTimer.current);
    toastTimer.current = setTimeout(() => setToast(null), 3200);
  }, []);

  const baseOrigin = typeof window !== "undefined" ? window.location.origin : "https://app.hyprvector.com";
  const publicBase = `${baseOrigin}/api/v1`;

  /* ---- boot: session check ---- */
  useEffect(() => {
    (async () => {
      const { ok, data } = await api("/api/keys/me");
      if (ok && data?.user) {
        setUser(data.user);
      } else {
        setUser(null);
      }
      setLoading(false);
    })();
  }, []);

  /* ---- load collections whenever user changes ---- */
  const loadCollections = useCallback(async () => {
    const { ok, data } = await api("/api/v1/collections");
    if (!ok) {
      if (data?.error === "upstream_unavailable") setEngineStatus("degraded");
      setCollections([]);
      return;
    }
    setEngineStatus("ok");
    const list = data?.result?.collections || [];
    const names = list.map((c) => c.name).filter(Boolean);
    setCollections(names);
    setSelected((prev) => (prev && names.includes(prev) ? prev : names[0] || ""));
    return names;
  }, []);

  useEffect(() => {
    if (user) loadCollections();
  }, [user, loadCollections]);

  /* ---- load points when selection changes ---- */
  const loadPoints = useCallback(async (name) => {
    if (!name) {
      setPoints([]);
      return;
    }
    const { ok, data } = await api(`/api/v1/collections/${encodeURIComponent(name)}/points/scroll`, {
      method: "POST",
      body: JSON.stringify({ limit: 25 }),
    });
    if (ok) setPoints(data?.result?.points || []);
    else setPoints([]);
  }, []);

  useEffect(() => {
    loadPoints(selected);
  }, [selected, loadPoints]);

  /* ---- auth ---- */
  async function createKey(e) {
    e.preventDefault();
    setAuthBusy(true);
    const { ok, data } = await api("/api/keys/create", {
      method: "POST",
      body: JSON.stringify({ email }),
    });
    setAuthBusy(false);
    if (ok && data?.user) {
      setUser(data.user);
      showToast("API key created — welcome to HyprVector Cloud.");
    } else {
      showToast(data?.message || "Could not create API key.", "error");
    }
  }

  async function regenerateKey() {
    if (!user) return;
    const { ok, data } = await api("/api/keys/create", {
      method: "POST",
      body: JSON.stringify({ email: user.email }),
    });
    if (ok && data?.user) {
      setUser(data.user);
      showToast("New API key generated. The old key is now inactive.");
    } else showToast("Could not regenerate key.", "error");
  }

  async function revokeKey() {
    const { ok } = await api("/api/keys/revoke", { method: "POST" });
    if (ok) {
      setUser(null);
      setCollections([]);
      showToast("API key revoked.");
    } else showToast("Could not revoke key.", "error");
  }

  /* ---- collections ---- */
  async function createCollection(e) {
    e.preventDefault();
    const name = newColl.trim().toLowerCase().replace(/[^a-z0-9_-]/g, "-");
    if (!name) return;
    const { ok, data } = await api(`/api/v1/collections/${encodeURIComponent(name)}`, {
      method: "PUT",
      body: JSON.stringify({ vectors: { size: 384, distance: "Cosine" } }),
    });
    if (ok) {
      setModal(null);
      setNewColl("");
      showToast(`Collection "${name}" created.`);
      const names = await loadCollections();
      if (names) setSelected(name);
    } else {
      showToast(data?.error === "upstream_unavailable" ? "Engine unreachable — try again shortly." : data?.message || data?.status?.error || "Could not create collection.", "error");
    }
  }

  async function deleteCollection() {
    if (!selected) return;
    const name = selected;
    const { ok } = await api(`/api/v1/collections/${encodeURIComponent(name)}`, { method: "DELETE" });
    setModal(null);
    if (ok) {
      showToast(`Collection "${name}" deleted.`);
      setSelected("");
      await loadCollections();
    } else showToast("Could not delete collection.", "error");
  }

  /* ---- insert point ---- */
  async function insertPoint(e) {
    e.preventDefault();
    if (!selected) return;
    let payload = {};
    try {
      payload = insertForm.payload.trim() ? JSON.parse(insertForm.payload) : {};
    } catch {
      showToast("Payload must be valid JSON.", "error");
      return;
    }
    const pt = {
      id: insertForm.id.trim() ? (Number.isNaN(Number(insertForm.id)) ? insertForm.id : Number(insertForm.id)) : Date.now(),
      text: insertForm.text,
      payload,
    };
    const { ok, data } = await api(`/api/v1/collections/${encodeURIComponent(selected)}/points`, {
      method: "PUT",
      body: JSON.stringify({ points: [pt] }),
    });
    if (ok) {
      setModal(null);
      setInsertForm({ id: "", text: "", payload: '{\n  "source": "manual"\n}' });
      showToast("Point upserted — embedding generated in ~3.25ms.");
      loadPoints(selected);
      api("/api/keys/me").then(({ ok: kOk, data: kData }) => kOk && setUser(kData.user));
    } else {
      showToast(data?.message || "Upsert failed.", "error");
    }
  }

  /* ---- semantic search ---- */
  async function runSearch(e) {
    e.preventDefault();
    if (!selected || !searchQ.trim()) return;
    setSearchBusy(true);
    const t0 = performance.now();
    const { ok, data } = await api(`/api/v1/collections/${encodeURIComponent(selected)}/points/search`, {
      method: "POST",
      body: JSON.stringify({ text: searchQ.trim(), limit: 5 }),
    });
    const ms = performance.now() - t0;
    setSearchBusy(false);
    if (ok) {
      setSearchResults(data?.result || []);
      setSearchMs(ms);
    } else {
      setSearchResults([]);
      setSearchMs(null);
      showToast(data?.message || "Search failed.", "error");
    }
  }

  /* ---- connect modal snippets ---- */
  const connectPy = useMemo(
    () => `import requests

BASE = "${publicBase}"
HEADERS = {"Authorization": "Bearer ${user?.apiKey || "hv-sk-..."}"}

res = requests.get(f"{BASE}/collections", headers=HEADERS)
print(res.json())`,
    [publicBase, user]
  );

  const connectJs = useMemo(
    () => `const res = await fetch("${publicBase}/collections", {
  headers: { "Authorization": "Bearer ${user?.apiKey || "hv-sk-..."}" }
});
console.log(await res.json());`,
    [publicBase, user]
  );

  /* ---------------- render ---------------- */

  if (loading) {
    return (
      <>
        <Navbar />
        <div className="auth-gate">
          <div className="spinner" />
        </div>
        <Footer />
      </>
    );
  }

  if (!user) {
    return (
      <>
        <Navbar />
        <div className="auth-gate">
          <div className="auth-card">
            <span className="badge badge-live">
              <span className="badge-dot" />
              Cloud Dashboard
            </span>
            <h2>
              Get your <span className="grad-text">free API key</span>
            </h2>
            <p>
              Enter your email — we&apos;ll generate a key instantly. 25,000 vectors, 5,000
              queries/day, built-in AI embeddings. No credit card required.
            </p>
            <form className="auth-form" onSubmit={createKey}>
              <div className="field">
                <label htmlFor="auth-email">Work email</label>
                <input
                  id="auth-email"
                  className="input"
                  type="email"
                  required
                  placeholder="you@company.com"
                  value={email}
                  onChange={(e) => setEmail(e.target.value)}
                />
              </div>
              <button className="btn btn-primary btn-block" type="submit" disabled={authBusy}>
                {authBusy ? "Generating key…" : "Get Free API Key →"}
              </button>
            </form>
            <p className="auth-foot">
              By continuing you agree to our <a href="/terms" style={{ color: "var(--muted)", textDecoration: "underline" }}>Terms</a> and{" "}
              <a href="/privacy" style={{ color: "var(--muted)", textDecoration: "underline" }}>Privacy Policy</a>.
              This demo uses a session cookie — GitHub / Google OAuth coming soon.
            </p>
          </div>
        </div>
        <Footer />
      </>
    );
  }

  const usedPct = Math.min(100, Math.round(((user.vectorsUsed || 0) / (user.vectorLimit || 25000)) * 100));

  return (
    <>
      <Navbar />
      <div className="dash">
        {/* ---------- top status bar ---------- */}
        <div className="dash-top">
          <div className="container dash-top-inner">
            <div>
              <div className="dash-title">
                Operations Center<span className="grad-text">.</span>
              </div>
              <div className="dash-sub">
                {user.email} · Plan: <strong style={{ color: "var(--text)" }}>{user.plan}</strong>
              </div>
            </div>
            <div className="row-actions">
              <button className={`status-pill ${engineStatus !== "ok" ? "degraded" : ""}`} type="button" title="Engine status">
                <span className="badge-dot" />
                {engineStatus === "ok" ? "All OK" : "Engine Offline"}
              </button>
              <button className="btn btn-ghost btn-sm" type="button" onClick={() => setModal("connect")}>
                Connect
              </button>
            </div>
          </div>
        </div>

        <div className="container">
          {/* ---------- KPI strip ---------- */}
          <div className="kpi-grid">
            <div className="kpi">
              <span className="kpi-label">Collections</span>
              <span className="kpi-value">{collections.length}</span>
              <span className="kpi-sub">in your namespace</span>
            </div>
            <div className="kpi">
              <span className="kpi-label">Vectors Used</span>
              <span className="kpi-value">
                {(user.vectorsUsed || 0).toLocaleString()} <span style={{ color: "var(--faint)", fontSize: 16 }}>/ {user.vectorLimit.toLocaleString()}</span>
              </span>
              <div className="kpi-bar">
                <div style={{ width: `${usedPct}%` }} />
              </div>
            </div>
            <div className="kpi">
              <span className="kpi-label">Built-in AI Status</span>
              <span className="kpi-value" style={{ color: "var(--accent)", fontSize: 21 }}>
                ● Operational
              </span>
              <span className="kpi-sub">3.25ms avg · 384-dim</span>
            </div>
            <div className="kpi">
              <span className="kpi-label">Search Latency</span>
              <span className="kpi-value">{searchMs !== null ? `${searchMs.toFixed(1)}ms` : "<20ms"}</span>
              <span className="kpi-sub">sub-20ms target</span>
            </div>
          </div>

          {/* ---------- panels ---------- */}
          <div className="dash-grid">
            {/* API key manager */}
            <section className="panel">
              <div className="panel-head">
                <h3 className="panel-title">API Key</h3>
                <button className="btn btn-ghost btn-sm" type="button" onClick={() => setModal("connect")}>
                  Connect Guide
                </button>
              </div>
              <div className="panel-body">
                <div className="key-row">
                  <div className="key-value">{user.apiKey}</div>
                  <CopyButton text={user.apiKey} label="Copy" />
                  <button className="btn btn-ghost btn-sm" type="button" onClick={regenerateKey}>
                    Regenerate
                  </button>
                  <button className="btn btn-danger btn-sm" type="button" onClick={revokeKey}>
                    Revoke
                  </button>
                </div>
                <div className="key-meta">
                  <span>Created {new Date(user.createdAt).toLocaleDateString()}</span>
                  <span>Format: hv-sk-•••• (32 hex)</span>
                  <span>Bearer auth · constant-time</span>
                </div>
              </div>
            </section>

            {/* collections */}
            <section className="panel">
              <div className="panel-head">
                <h3 className="panel-title">Collections</h3>
                <div className="row-actions">
                  <button className="btn btn-primary btn-sm" type="button" onClick={() => setModal("createCollection")}>
                    + Create Collection
                  </button>
                  {selected ? (
                    <button className="btn btn-danger btn-sm" type="button" onClick={() => setModal("deleteCollection")}>
                      Delete
                    </button>
                  ) : null}
                </div>
              </div>
              <div className="panel-body">
                {collections.length === 0 ? (
                  <div className="empty-note">
                    No collections yet. Create one — 384-dim, Cosine distance, ready for built-in
                    embeddings.
                  </div>
                ) : (
                  <div className="coll-list">
                    {collections.map((name) => (
                      <div
                        key={name}
                        className={`coll-item ${selected === name ? "selected" : ""}`}
                        onClick={() => setSelected(name)}
                        role="button"
                        tabIndex={0}
                        onKeyDown={(e) => e.key === "Enter" && setSelected(name)}
                      >
                        <span className="coll-name">{name}</span>
                        <span className="chip">384 · Cosine</span>
                      </div>
                    ))}
                  </div>
                )}
              </div>
            </section>

            {/* semantic search playground */}
            <section className="panel panel-full">
              <div className="panel-head">
                <h3 className="panel-title">Live Semantic Search</h3>
                {searchMs !== null ? <span className="latency">⚡ round-trip {searchMs.toFixed(1)}ms</span> : null}
              </div>
              <div className="panel-body">
                <form className="search-bar" onSubmit={runSearch}>
                  <input
                    className="input"
                    placeholder={`Ask anything${selected ? ` in "${selected}"` : " (create a collection first)"}…`}
                    value={searchQ}
                    onChange={(e) => setSearchQ(e.target.value)}
                    disabled={!selected}
                  />
                  <button className="btn btn-primary" type="submit" disabled={!selected || searchBusy}>
                    {searchBusy ? "Searching…" : "Search →"}
                  </button>
                </form>

                {searchResults.length > 0 ? (
                  <div className="result-list">
                    {searchResults.map((r) => {
                      const score = typeof r.score === "number" ? r.score : 0;
                      return (
                        <div className="result-item" key={String(r.id)}>
                          <div className="result-top">
                            <span className="result-id">id: {String(r.id)}</span>
                            <span className="result-score">{score.toFixed(4)}</span>
                          </div>
                          <div className="score-bar">
                            <div style={{ width: `${Math.max(2, Math.min(100, score * 100))}%` }} />
                          </div>
                          <div className="result-text">
                            {(r.payload && (r.payload.text || JSON.stringify(r.payload))) || "(no payload)"}
                          </div>
                        </div>
                      );
                    })}
                  </div>
                ) : (
                  <div className="empty-note" style={{ marginTop: 18 }}>
                    {selected
                      ? "Run a query — results show relevance scores and round-trip latency."
                      : "Select or create a collection to start searching."}
                  </div>
                )}
              </div>
            </section>

            {/* points explorer */}
            <section className="panel panel-full">
              <div className="panel-head">
                <h3 className="panel-title">Points Explorer {selected ? <span className="mono" style={{ color: "var(--faint)", fontSize: 12 }}>· {selected}</span> : null}</h3>
                <div className="row-actions">
                  <button className="btn btn-ghost btn-sm" type="button" onClick={() => loadPoints(selected)} disabled={!selected}>
                    Refresh
                  </button>
                  <button className="btn btn-primary btn-sm" type="button" onClick={() => setModal("insert")} disabled={!selected}>
                    + Insert Point
                  </button>
                </div>
              </div>
              <div className="panel-body table-scroll">
                {points.length === 0 ? (
                  <div className="empty-note">No points yet. Insert one and the built-in AI embeds it instantly.</div>
                ) : (
                  <table className="data-table">
                    <thead>
                      <tr>
                        <th>ID</th>
                        <th>Text</th>
                        <th>Payload</th>
                      </tr>
                    </thead>
                    <tbody>
                      {points.map((p) => (
                        <tr key={String(p.id)}>
                          <td className="mono-cell">{String(p.id)}</td>
                          <td>{p.payload?.text || p.text || "—"}</td>
                          <td className="mono-cell" style={{ color: "var(--muted)", fontSize: 12 }}>
                            {JSON.stringify(
                              Object.fromEntries(Object.entries(p.payload || {}).filter(([k]) => k !== "text"))
                            )}
                          </td>
                        </tr>
                      ))}
                    </tbody>
                  </table>
                )}
              </div>
            </section>
          </div>
        </div>
      </div>

      {/* ---------- modals ---------- */}
      {modal === "connect" ? (
        <Modal
          title="Connect to HyprVector"
          desc="One base URL, one API key. Copy the snippet for your language and start shipping."
          onClose={() => setModal(null)}
          footer={<button className="btn btn-primary" type="button" onClick={() => setModal(null)}>Done</button>}
        >
          <div className="field">
            <label>Base URL</label>
            <div className="key-row">
              <div className="key-value">{publicBase}</div>
              <CopyButton text={publicBase} label="Copy" />
            </div>
          </div>
          <div className="field" style={{ marginTop: 15 }}>
            <label>API Key</label>
            <div className="key-row">
              <div className="key-value">{user.apiKey}</div>
              <CopyButton text={user.apiKey} label="Copy" />
            </div>
          </div>
          <div className="modal-code">
            <div className="code-block">
              <div className="code-head">
                <span className="code-lang">python</span>
                <CopyButton text={connectPy} />
              </div>
              <pre>
                <code>
                  <CodeHighlight code={connectPy} />
                </code>
              </pre>
            </div>
            <div className="code-block" style={{ marginTop: 12 }}>
              <div className="code-head">
                <span className="code-lang">javascript</span>
                <CopyButton text={connectJs} />
              </div>
              <pre>
                <code>
                  <CodeHighlight code={connectJs} />
                </code>
              </pre>
            </div>
          </div>
        </Modal>
      ) : null}

      {modal === "createCollection" ? (
        <Modal
          title="Create Collection"
          desc="384 dimensions with Cosine distance — matched to the built-in AI embeddings."
          onClose={() => setModal(null)}
          footer={
            <>
              <button className="btn btn-ghost" type="button" onClick={() => setModal(null)}>Cancel</button>
              <button className="btn btn-primary" type="submit" form="create-coll-form">Create Collection</button>
            </>
          }
        >
          <form id="create-coll-form" onSubmit={createCollection}>
            <div className="field">
              <label htmlFor="coll-name">Collection name</label>
              <input
                id="coll-name"
                className="input"
                placeholder="e.g. docs"
                value={newColl}
                onChange={(e) => setNewColl(e.target.value)}
                required
                autoFocus
              />
            </div>
            <div className="form-grid" style={{ marginTop: 15 }}>
              <div className="field">
                <label>Dimensions</label>
                <input className="input" value="384" disabled />
              </div>
              <div className="field">
                <label>Distance</label>
                <select className="select" defaultValue="Cosine" disabled>
                  <option>Cosine</option>
                </select>
              </div>
            </div>
          </form>
        </Modal>
      ) : null}

      {modal === "deleteCollection" ? (
        <Modal
          title={`Delete "${selected}"?`}
          desc="This permanently removes the collection and all of its points. This action cannot be undone."
          onClose={() => setModal(null)}
          footer={
            <>
              <button className="btn btn-ghost" type="button" onClick={() => setModal(null)}>Cancel</button>
              <button className="btn btn-danger" type="button" onClick={deleteCollection}>Delete Collection</button>
            </>
          }
        />
      ) : null}

      {modal === "insert" ? (
        <Modal
          title="Insert Point"
          desc={`Upsert into "${selected}" — plain text is embedded automatically (3.25ms).`}
          onClose={() => setModal(null)}
          footer={
            <>
              <button className="btn btn-ghost" type="button" onClick={() => setModal(null)}>Cancel</button>
              <button className="btn btn-primary" type="submit" form="insert-point-form">Upsert Point</button>
            </>
          }
        >
          <form id="insert-point-form" onSubmit={insertPoint}>
            <div className="form-grid">
              <div className="field">
                <label htmlFor="pt-id">Point ID (optional)</label>
                <input
                  id="pt-id"
                  className="input"
                  placeholder="auto-generated"
                  value={insertForm.id}
                  onChange={(e) => setInsertForm({ ...insertForm, id: e.target.value })}
                />
              </div>
              <div className="field">
                <label>Embedding</label>
                <input className="input" value="Built-in AI · 384-dim" disabled />
              </div>
            </div>
            <div className="field" style={{ marginTop: 15 }}>
              <label htmlFor="pt-text">Text</label>
              <textarea
                id="pt-text"
                className="textarea"
                style={{ minHeight: 80, fontFamily: "inherit", fontSize: 14 }}
                placeholder="Plain text — the engine generates the vector for you…"
                value={insertForm.text}
                onChange={(e) => setInsertForm({ ...insertForm, text: e.target.value })}
                required
              />
            </div>
            <div className="field" style={{ marginTop: 15 }}>
              <label htmlFor="pt-payload">Metadata payload (JSON)</label>
              <textarea
                id="pt-payload"
                className="textarea"
                value={insertForm.payload}
                onChange={(e) => setInsertForm({ ...insertForm, payload: e.target.value })}
              />
            </div>
          </form>
        </Modal>
      ) : null}

      {toast ? (
        <div className="toast-wrap">
          <div className={`toast ${toast.kind === "error" ? "error" : ""}`}>{toast.msg}</div>
        </div>
      ) : null}

      <Footer />
    </>
  );
}
