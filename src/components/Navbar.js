"use client";

import { useEffect, useState } from "react";

const LINKS = [
  { label: "Product", href: "/#products" },
  { label: "Pricing", href: "/#pricing" },
  { label: "Docs", href: "/docs" },
  { label: "Dashboard", href: "/dashboard" },
];

export default function Navbar() {
  const [open, setOpen] = useState(false);
  const [theme, setTheme] = useState("light");
  const [ctaHref, setCtaHref] = useState("/signup");

  useEffect(() => {
    const t = document.documentElement.getAttribute("data-theme") || "light";
    setTheme(t === "dark" ? "dark" : "light");
    fetch("/api/auth/me", { cache: "no-store" })
      .then((r) => {
        if (r.ok) setCtaHref("/dashboard");
      })
      .catch(() => {});
  }, []);

  function toggleTheme() {
    const next = theme === "light" ? "dark" : "light";
    setTheme(next);
    document.documentElement.setAttribute("data-theme", next);
    try {
      localStorage.setItem("hv-theme", next);
    } catch {
      /* ignore */
    }
  }

  return (
    <>
      <header className="navbar">
        <div className="container navbar-inner">
          <a href="/" className="nav-logo" aria-label="HyprVector home">
            <img src="/logo.png" alt="HyprVector logo" className="nav-logo-img" />
            <span className="nav-logo-word">
              <span className="hv-white">Hypr</span>
              <span className="grad-text">Vector</span>
            </span>
          </a>

          <nav className="nav-links" aria-label="Main">
            {LINKS.map((l) => (
              <a key={l.label} className="nav-link" href={l.href}>
                {l.label}
              </a>
            ))}
          </nav>

          <div className="nav-actions">
            <button
              type="button"
              className="theme-toggle"
              onClick={toggleTheme}
              aria-label={theme === "light" ? "Switch to black theme" : "Switch to white theme"}
              title={theme === "light" ? "Black theme" : "White theme"}
            >
              {theme === "light" ? (
                /* moon — switch to black */
                <svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.9" strokeLinecap="round" strokeLinejoin="round">
                  <path d="M20.5 14.5A8.5 8.5 0 1 1 9.5 3.5a7 7 0 0 0 11 11z" />
                </svg>
              ) : (
                /* sun — switch to white */
                <svg width="17" height="17" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.9" strokeLinecap="round" strokeLinejoin="round">
                  <circle cx="12" cy="12" r="4.2" />
                  <path d="M12 2.5v2.4M12 19.1v2.4M2.5 12h2.4M19.1 12h2.4M5 5l1.7 1.7M17.3 17.3 19 19M5 19l1.7-1.7M17.3 6.7 19 5" />
                </svg>
              )}
            </button>
            <a className="btn btn-primary btn-sm" href={ctaHref}>
              Get Free API Key
            </a>
            <button
              className={`nav-burger ${open ? "open" : ""}`}
              aria-label="Toggle menu"
              aria-expanded={open}
              onClick={() => setOpen((v) => !v)}
            >
              <span />
              <span />
            </button>
          </div>
        </div>
      </header>

      <div className={`nav-mobile ${open ? "open" : ""}`}>
        {LINKS.map((l) => (
          <a key={l.label} className="nav-link" href={l.href} onClick={() => setOpen(false)}>
            {l.label}
          </a>
        ))}
        <a className="btn btn-primary" href={ctaHref} onClick={() => setOpen(false)}>
          Get Free API Key
        </a>
      </div>
    </>
  );
}
