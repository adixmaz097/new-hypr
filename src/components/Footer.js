export default function Footer() {
  return (
    <footer className="footer">
      <div className="container">
        <div className="footer-grid">
          <div>
            <a href="/" className="nav-logo">
              <svg className="nav-logo-mark" viewBox="0 0 32 32" fill="none" aria-hidden="true">
                <defs>
                  <linearGradient id="hvgf" x1="0" y1="0" x2="32" y2="32">
                    <stop offset="0%" stopColor="#00e599" />
                    <stop offset="55%" stopColor="#22d3ee" />
                    <stop offset="100%" stopColor="#8b5cf6" />
                  </linearGradient>
                </defs>
                <rect x="1.5" y="1.5" width="29" height="29" rx="8" stroke="url(#hvgf)" strokeWidth="2" />
                <path d="M9 22 L14 10 L18 18 L23 10" stroke="url(#hvgf)" strokeWidth="2.4" strokeLinecap="round" strokeLinejoin="round" fill="none" />
              </svg>
              <span>
                Hypr<span className="grad-text">Vector</span>
              </span>
            </a>
            <p className="footer-brand-desc">
              The Backend Built for AI Agents &amp; Apps. Cloud vector database with
              built-in Artificial Intelligence (AI) embeddings — one link, one API key.
            </p>
          </div>

          <div>
            <div className="footer-col-title">Product</div>
            <div className="footer-links">
              <a href="/#products">HyprVector</a>
              <a href="/#products">Managed Valkey</a>
              <a href="/#features">Features</a>
              <a href="/#pricing">Pricing</a>
            </div>
          </div>

          <div>
            <div className="footer-col-title">Developers</div>
            <div className="footer-links">
              <a href="/docs">Docs</a>
              <a href="/docs#quickstart">Quickstart</a>
              <a href="/dashboard">Dashboard</a>
              <a href="/contact">Contact</a>
            </div>
          </div>

          <div>
            <div className="footer-col-title">Legal</div>
            <div className="footer-links">
              <a href="/privacy">Privacy Policy</a>
              <a href="/terms">Terms of Service</a>
              <a href="/refund">Refund Policy</a>
              <a href="/contact">Support</a>
            </div>
          </div>
        </div>

        <div className="footer-bottom">
          <span>© 2026 HyprVector Cloud. All rights reserved.</span>
          <span className="mono">The Backend Built for AI Agents &amp; Apps</span>
        </div>
      </div>
    </footer>
  );
}
