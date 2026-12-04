"use client";

import { useState } from "react";

const PLANS = [
  {
    name: "Free",
    desc: "Everything you need to start building.",
    inr: "₹0",
    usd: "$0",
    popular: false,
    cta: "Get Free API Key →",
    href: "/dashboard",
    ghost: true,
    features: [
      "25,000 Vectors",
      "5,000 Queries / day",
      "Built-in AI Embeddings",
      "1 Collection",
      "No credit card required",
    ],
  },
  {
    name: "Standard",
    desc: "For production apps and growing agents.",
    inr: "₹599",
    usd: "$9",
    popular: true,
    cta: "Start Standard →",
    href: "/dashboard",
    ghost: false,
    features: [
      "500,000 Vectors",
      "100,000 Queries / day",
      "Unlimited Collections",
      "Priority Speed",
    ],
  },
  {
    name: "Startup",
    desc: "High volume, backed by our engineers.",
    inr: "₹1,999",
    usd: "$25",
    popular: false,
    cta: "Talk to Us →",
    href: "/contact",
    ghost: true,
    features: [
      "2,000,000 Vectors",
      "High Rate Limits",
      "Daily Backups",
      "Direct Engineering Support",
    ],
  },
];

export default function PricingToggle() {
  const [currency, setCurrency] = useState("INR");

  return (
    <>
      <div className="pricing-toggle" role="tablist" aria-label="Currency">
        <button
          type="button"
          role="tab"
          aria-selected={currency === "INR"}
          className={currency === "INR" ? "active" : ""}
          onClick={() => setCurrency("INR")}
        >
          INR ₹
        </button>
        <button
          type="button"
          role="tab"
          aria-selected={currency === "USD"}
          className={currency === "USD" ? "active" : ""}
          onClick={() => setCurrency("USD")}
        >
          USD $
        </button>
      </div>

      <div className="pricing-grid">
        {PLANS.map((p) => (
          <article key={p.name} className={`card price-card ${p.popular ? "popular" : ""}`}>
            {p.popular && <span className="popular-tag">Most Popular</span>}
            <div>
              <div className="price-name">{p.name}</div>
              <p className="price-desc">{p.desc}</p>
            </div>
            <div className="price-amount">
              <span className="num">{currency === "INR" ? p.inr : p.usd}</span>
              <span className="per">per month</span>
            </div>
            <ul className="price-features">
              {p.features.map((f) => (
                <li key={f}>{f}</li>
              ))}
            </ul>
            <a className={`btn ${p.ghost ? "btn-ghost" : "btn-primary"} btn-block price-cta`} href={p.href}>
              {p.cta}
            </a>
          </article>
        ))}
      </div>
    </>
  );
}
