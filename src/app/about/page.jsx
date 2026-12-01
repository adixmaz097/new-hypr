import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";
import Reveal from "@/components/Reveal";
import "./about.css";

export const metadata = {
  title: "About — HyprVector",
  description: "HyprVector builds the backend for AI agents & apps: cloud vector search with built-in AI embeddings and managed Valkey.",
};

export default function AboutPage() {
  return (
    <>
      <Navbar />

      {/* ---------- header ---------- */}
      <section className="section" style={{ paddingTop: 120 }}>
        <div className="container">
          <div className="section-head" style={{ maxWidth: 780, margin: "0 auto", textAlign: "center", alignItems: "center" }}>
            <div className="section-tag"># About HyprVector</div>
            <h1 className="section-title" style={{ fontSize: "clamp(32px, 5vw, 52px)" }}>
              The backend built for <span className="grad-text">AI agents & apps.</span>
            </h1>
            <p className="section-sub" style={{ maxWidth: 640 }}>
              We are building the data layer for the agent era — so every developer can ship
              grounded, memory-powered AI without stitching together five different services.
            </p>
          </div>

          <Reveal>
            <p className="about-lead" style={{ marginTop: 36 }}>
              HyprVector started with a simple frustration: building an AI app meant signing up for a
              vector database, an embedding provider, a cache, and an orchestrator — then paying for
              all of them and gluing them together. <strong>We thought the database should just do it.</strong>{" "}
              So we built one where storage, embeddings and retrieval live behind a single API link and
              a single API key.
            </p>
          </Reveal>

          {/* ---------- what we build ---------- */}
          <Reveal delay={0.05}>
            <div className="about-grid">
            <article className="card">
              <div className="product-icon product-icon-cube">
                <img src="/logo.png" alt="HyprVector brand logo" className="product-logo-img" />
              </div>
              <h3 className="product-title">HyprVector</h3>
              <p className="product-desc">
                Cloud Vector Database with Built-in AI Embeddings. Store text, get vectors
                automatically, and search in milliseconds — no separate embedding provider, no extra
                keys, no extra bills.
              </p>
              <div className="about-cta" style={{ marginTop: 20, justifyContent: "flex-start" }}>
                <a className="btn btn-primary btn-sm" href="/signup">
                  Get Free API Key →
                </a>
                <a className="btn btn-ghost btn-sm" href="/docs">
                  Read Docs
                </a>
              </div>
            </article>

            <article className="card">
              <div className="product-icon">
                <img src="/valkey-logo.png" alt="Valkey logo" className="product-logo-img" />
              </div>
              <h3 className="product-title">Managed Valkey</h3>
              <p className="product-desc">
                Ultra-fast in-memory key-value cache & agent session store — Redis-compatible API,
                fully managed. High-speed cache, sessions and agent state, right next to your vectors.
              </p>
              <div className="about-cta" style={{ marginTop: 20, justifyContent: "flex-start" }}>
                <a className="btn btn-ghost btn-sm" href="/#products">
                  Join the Waitlist
                </a>
              </div>
            </article>
          </div>
          </Reveal>

          {/* ---------- how we think ---------- */}
          <Reveal delay={0.05}>
            <div className="about-values">
            <div className="card about-value">
              <span className="chip">01</span>
              <h3>Built-in embeddings</h3>
              <p>
                Text in, vectors out — generated server-side in ~3.25ms. No external embedding API,
                no extra keys, no extra bills.
              </p>
            </div>
            <div className="card about-value">
              <span className="chip">02</span>
              <h3>One Link, One Key</h3>
              <p>
                An OpenRouter-style REST endpoint. One base URL, one Bearer key, collections and
                per-user isolation handled for you.
              </p>
            </div>
            <div className="card about-value">
              <span className="chip">03</span>
              <h3>Fast by default</h3>
              <p>
                Sub-20ms live search at 97.5% Recall@10 with a low, flat memory footprint — built for
                real-time agent loops.
              </p>
            </div>
            <div className="card about-value">
              <span className="chip">04</span>
              <h3>Honest pricing</h3>
              <p>
                Start free, upgrade when you grow. No hidden fees, no credit card to try, no
                surprise invoices at the end of the month.
              </p>
            </div>
          </div>
          </Reveal>

          {/* ---------- numbers ---------- */}
          <Reveal delay={0.05}>
            <div className="about-stats">
            <div className="card about-stat">
              <span className="num">3.25ms</span>
              <span className="lbl">Built-in Embed</span>
            </div>
            <div className="card about-stat">
              <span className="num">&lt;20ms</span>
              <span className="lbl">Live Search</span>
            </div>
            <div className="card about-stat">
              <span className="num">97.5%</span>
              <span className="lbl">Recall@10</span>
            </div>
            <div className="card about-stat">
              <span className="num">174 MB</span>
              <span className="lbl">RAM @ 1M Vectors</span>
            </div>
          </div>
          </Reveal>

          {/* ---------- CTA ---------- */}
          <Reveal>
            <div className="about-cta">
            <a className="btn btn-primary" href="/signup">
              Get Free API Key →
            </a>
            <a className="btn btn-ghost" href="/contact">
              Talk to Us
            </a>
          </div>
          </Reveal>
        </div>
      </section>

      <Footer />
    </>
  );
}
