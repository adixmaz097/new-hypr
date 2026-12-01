"use client";

import { useState } from "react";

const LINKS = [
  { label: "Product", href: "/#products" },
  { label: "Pricing", href: "/#pricing" },
  { label: "Docs", href: "/docs" },
  { label: "Dashboard", href: "/dashboard" },
];

export default function Navbar() {
  const [open, setOpen] = useState(false);

  return (
    <>
      <header className="navbar">
        <div className="container navbar-inner">
          <a href="/" className="nav-logo" aria-label="HyprVector home">
            <svg className="nav-logo-mark" viewBox="0 0 32 32" fill="none" aria-hidden="true">
              <defs>
                <linearGradient id="hvg" x1="0" y1="0" x2="32" y2="32">
                  <stop offset="0%" stopColor="#00e599" />
                  <stop offset="55%" stopColor="#22d3ee" />
                  <stop offset="100%" stopColor="#8b5cf6" />
                </linearGradient>
              </defs>
              <rect x="1.5" y="1.5" width="29" height="29" rx="8" stroke="url(#hvg)" strokeWidth="2" />
              <path d="M9 22 L14 10 L18 18 L23 10" stroke="url(#hvg)" strokeWidth="2.4" strokeLinecap="round" strokeLinejoin="round" fill="none" />
            </svg>
            <span>
              Hypr<span className="grad-text">Vector</span>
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
            <a className="btn btn-primary btn-sm" href="/dashboard">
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
        <a className="btn btn-primary" href="/dashboard" onClick={() => setOpen(false)}>
          Get Free API Key
        </a>
      </div>
    </>
  );
}
