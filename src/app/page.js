import "./home.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";
import Marquee from "@/components/Marquee";
import PricingToggle from "@/components/PricingToggle";
import WaitlistForm from "@/components/WaitlistForm";
import CopyButton from "@/components/CopyButton";
import CodeHighlight from "@/components/CodeHighlight";
import FeatureTree from "@/components/FeatureTree";
import QsTimeline from "@/components/QsTimeline";
import AiBrain from "@/components/AiBrain";

export const metadata = {
  title: "HyprVector — Cloud Vector Database with Built-in AI Embeddings",
  description:
    "HyprVector combines vector storage and built-in Artificial Intelligence (AI) embeddings behind one API link and key — retrieve grounded context in milliseconds.",
};

const QUICKSTART_PY = `import requests

BASE = "https://api.hyprvector.com/v1"
HEADERS = {"Authorization": "Bearer hv_your_api_key"}

# Upsert plain text — embeddings are generated for you
requests.put(f"{BASE}/collections/docs/points", headers=HEADERS,
    json={"points": [{"id": 1, "text": "HyprVector embeds text natively"}]})

# Search with plain text — zero external embedder
res = requests.post(f"{BASE}/collections/docs/points/search", headers=HEADERS,
    json={"text": "how does embedding work?", "limit": 3})
print(res.json())`;

const BENCH = [
  { value: "3.25ms", label: "Built-in Embed" },
  { value: "<20ms", label: "Live Search" },
  { value: "97.5%", label: "Recall@10" },
  { value: "174 MB", label: "RAM @ 1M Vectors" },
];

export default function HomePage() {
  return (
    <>
      <Navbar />

      {/* ---------- HERO ---------- */}
      <section className="hero">
        <AiBrain />
        <div className="hero-orb orb-a" />
        <div className="hero-orb orb-b" />
        <div className="hero-orb orb-c" />
        <div className="hero-glow" />
        <div className="hero-grid-bg" />

        <div className="container hero-inner">
          <span className="badge badge-live">
            <span className="badge-dot" />
            Cloud Vector Database · Built-in AI
          </span>

          <h1 className="hero-title">
            Find Anything In <span className="grad-text">A Different Dimension.</span>
          </h1>

          <p className="hero-sub">
            HyprVector combines vector storage and built-in Artificial Intelligence (AI)
            embeddings behind one API link and key — retrieve grounded context in milliseconds.
          </p>

          <div className="hero-cta">
            <a className="btn btn-primary" href="/dashboard">
              Get Free API Key →
            </a>
            <a className="btn btn-ghost" href="/docs">
              Read the Docs
            </a>
          </div>
        </div>

        <div className="container hero-foot">
          <span className="hero-scroll">
            <a href="#products">Scroll to explore ↓</a>
          </span>
          <span className="hero-stats">Built-in Embeddings · 3.25ms Embed · 97.5% Recall</span>
        </div>
      </section>

      <Marquee />

      {/* ---------- #01 PRODUCTS ---------- */}
      <section className="section" id="products">
        <div className="container">
          <div className="section-head">
            <div className="section-tag">#01 — Platform</div>
            <h2 className="section-title">
              Two products. <span className="grad-text">One simple platform.</span>
            </h2>
            <p className="section-sub">
              Everything an AI agent or app needs to remember, retrieve and respond — behind
              one API link and one API key.
            </p>
          </div>

          <div className="product-grid">
            {/* HyprVector */}
            <article className="card product-card live">
              <div style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: 12 }}>
                <div className="product-icon">
                  <svg width="26" height="26" viewBox="0 0 32 32" fill="none">
                    <defs>
                      <linearGradient id="pg1" x1="0" y1="0" x2="32" y2="32">
                        <stop offset="0%" stopColor="#55a5ff" />
                        <stop offset="100%" stopColor="#665ef1" />
                      </linearGradient>
                    </defs>
                    <path d="M6 24 L12 8 L17 19 L26 6" stroke="url(#pg1)" strokeWidth="2.6" strokeLinecap="round" strokeLinejoin="round" />
                  </svg>
                </div>
                <span className="badge badge-live">
                  <span className="badge-dot" />
                  Live Now
                </span>
              </div>

              <h3 className="product-title">HyprVector</h3>
              <p className="product-desc">
                Managed Vector Database + Built-in AI Embeddings. Store text, get vectors
                automatically and search in milliseconds — no separate embedding provider.
              </p>

              <ul className="product-list">
                <li>Plain-text upsert — embeddings generated server-side</li>
                <li>Sub-20ms semantic search at 97.5% Recall@10</li>
                <li>Collections + 1 API Link + 1 API Key</li>
              </ul>

              <div className="card-cta" style={{ display: "flex", gap: 10, flexWrap: "wrap" }}>
                <a className="btn btn-primary btn-sm" href="/dashboard">
                  Get Free API Key →
                </a>
                <a className="btn btn-ghost btn-sm" href="/docs">
                  Read Docs
                </a>
              </div>
            </article>

            {/* Managed Valkey */}
            <article className="card product-card soon">
              <div style={{ display: "flex", alignItems: "center", justifyContent: "space-between", gap: 12 }}>
                <div className="product-icon">
                  <svg width="26" height="26" viewBox="0 0 32 32" fill="none">
                    <defs>
                      <linearGradient id="pg2" x1="0" y1="0" x2="32" y2="32">
                        <stop offset="0%" stopColor="#665ef1" />
                        <stop offset="100%" stopColor="#7b0ff0" />
                      </linearGradient>
                    </defs>
                    <rect x="5" y="5" width="22" height="22" rx="6" stroke="url(#pg2)" strokeWidth="2.4" />
                    <path d="M11 16h10M16 11v10" stroke="url(#pg2)" strokeWidth="2.4" strokeLinecap="round" />
                  </svg>
                </div>
                <span className="badge badge-soon">Coming Soon</span>
              </div>

              <h3 className="product-title">Managed Valkey</h3>
              <p className="product-desc">
                Ultra-fast in-memory Key-Value cache &amp; agent session store. High-speed
                cache, sessions &amp; agent state — Redis-compatible API, fully managed.
              </p>

              <ul className="product-list">
                <li>Redis-compatible commands your agents already know</li>
                <li>Sub-millisecond reads for hot context</li>
                <li>Native integration with HyprVector collections</li>
              </ul>

              <div className="card-cta">
                <WaitlistForm />
              </div>
            </article>
          </div>
        </div>
      </section>

      {/* ---------- #02 FEATURES ---------- */}
      <section className="section" id="features" style={{ background: "var(--panel)", borderTop: "1px solid var(--border)", borderBottom: "1px solid var(--border)" }}>
        <div className="container">
          <div className="section-head">
            <div className="section-tag">#02 — Core Features</div>
            <h2 className="section-title">
              Everything you need to <span className="grad-text">ship AI retrieval.</span>
            </h2>
            <p className="section-sub">
              Built for AI agents and apps that need grounded context — fast, simple and
              production-ready from day one.
            </p>
          </div>

          <FeatureTree />
        </div>
      </section>

      {/* ---------- #03 QUICKSTART ---------- */}
      <section className="section" id="quickstart">
        <div className="container">
          <div className="section-head">
            <div className="section-tag">#03 — Quickstart</div>
            <h2 className="section-title">
              Zero to semantic search <span className="grad-text">in four lines.</span>
            </h2>
            <p className="section-sub">
              Plain text in, grounded context out. No external embedder, no model hosting, no
              extra API keys.
            </p>
          </div>

          <div className="quickstart-grid">
            <div>
              <div className="code-block">
                <div className="code-head">
                  <span className="code-lang">python · quickstart</span>
                  <CopyButton text={QUICKSTART_PY} />
                </div>
                <pre>
                  <code>
                    <CodeHighlight code={QUICKSTART_PY} />
                  </code>
                </pre>
              </div>
              <p className="quickstart-note">
                Base URL <code>https://api.hyprvector.com/v1</code> · Auth{" "}
                <code>Authorization: Bearer hv_your_api_key</code> · Plain text upsert &amp; search
                with zero external embedder.
              </p>
            </div>

            <QsTimeline />
          </div>
        </div>
      </section>

      {/* ---------- #04 PRICING ---------- */}
      <section
        className="section"
        id="pricing"
        style={{ background: "var(--panel)", borderTop: "1px solid var(--border)" }}
      >
        <div className="container">
          <div className="section-head" style={{ display: "flex", flexDirection: "column", alignItems: "flex-start" }}>
            <div className="section-tag">#04 — Pricing</div>
            <h2 className="section-title">
              Simple pricing that <span className="grad-text">scales with you.</span>
            </h2>
            <p className="section-sub">
              Start free, upgrade when you grow. No hidden fees, no credit card required to try.
            </p>
            <PricingToggle />
          </div>
        </div>
      </section>

      <Footer />
    </>
  );
}
