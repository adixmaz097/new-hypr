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
