"use client";

import { useEffect, useRef } from "react";

const FEATURES = [
  {
    n: "01",
    color: "#55a5ff",
    title: "Built-in AI Embeddings",
    desc: "384-dim embeddings generated in 3.25ms — no external embedding API, no extra keys, no extra bills.",
    chips: ["3.25ms", "384-dim"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <path d="M11 2.5l2.1 5.9 5.9 2.1-5.9 2.1L11 18.5l-2.1-5.9L3 10.5l5.9-2.1L11 2.5z" />
        <path d="M18.5 15l1 2.7 2.7 1-2.7 1-1 2.7-1-2.7-2.7-1 2.7-1 1-2.7z" />
      </svg>
    ),
  },
  {
    n: "02",
    color: "#4f7dff",
    title: "RaBitQ-SSD Search Engine",
    desc: "Sub-20ms retrieval at 97.5% Recall@10 with a low memory footprint that stays flat as your data grows.",
    chips: ["<20ms", "97.5% Recall@10"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <circle cx="13" cy="11" r="6.5" />
        <path d="M20.5 20.5l-4-4" />
        <path d="M2 8.5h3M1.5 12h3.5M2.5 15.5h2.5" />
      </svg>
    ),
  },
  {
    n: "03",
    color: "#665ef1",
    title: "One Link, One API Key",
    desc: "OpenRouter-style REST endpoint. One base URL, one Bearer key, zero infrastructure to manage.",
    chips: ["1 link", "1 API key"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <circle cx="7.5" cy="12" r="4.5" />
        <path d="M12 12h9.5" />
        <path d="M18 12v3.5M15 12v2.5" />
      </svg>
    ),
  },
  {
    n: "04",
    color: "#7d5bf5",
    title: "Rich Metadata Filtering",
    desc: "must, must_not and range JSON filters narrow every query to exactly the context your agent needs.",
    chips: ["must", "must_not", "range"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <path d="M3 4.5h18l-7.2 8.7v5.3l-3.6 2.2v-7.5L3 4.5z" />
      </svg>
    ),
  },
  {
    n: "05",
    color: "#9040f0",
    title: "Durable WAL Persistence",
    desc: "Append-only Write-Ahead Log keeps every point safe through restarts and crashes — no data loss windows.",
    chips: ["append-only", "crash-safe"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <ellipse cx="12" cy="5.5" rx="8" ry="3" />
        <path d="M4 5.5v13c0 1.7 3.6 3 8 3s8-1.3 8-3v-13" />
        <path d="M4 12c0 1.7 3.6 3 8 3s8-1.3 8-3" />
      </svg>
    ),
  },
  {
    n: "06",
    color: "#a83ee8",
    title: "Production Security",
    desc: "Namespace isolation per account, 2MB payload cap and constant-time Bearer authentication on every request.",
    chips: ["namespace isolation", "2MB cap"],
    icon: (
      <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8" strokeLinecap="round" strokeLinejoin="round">
        <path d="M12 2.5l8 3.5v6c0 4.9-3.4 8.9-8 9.5-4.6-.6-8-4.6-8-9.5v-6l8-3.5z" />
        <rect x="9.2" y="11" width="5.6" height="5" rx="1.2" />
        <path d="M10.4 11V9.6a1.6 1.6 0 0 1 3.2 0V11" />
      </svg>
    ),
  },
];

export default function FeatureTree() {
  const ref = useRef(null);

  useEffect(() => {
    const el = ref.current;
    if (!el) return;
    const io = new IntersectionObserver(
      (entries) => {
        entries.forEach((e) => {
          if (e.isIntersecting) {
            el.classList.add("visible");
            io.disconnect();
          }
        });
      },
      { threshold: 0.12 }
    );
    io.observe(el);
    return () => io.disconnect();
  }, []);

  return (
    <div className="tree" ref={ref}>
      <div className="tree-trunk" />
      {FEATURES.map((f, i) => (
        <div
          className={`tree-node ${i % 2 === 0 ? "left" : "right"}`}
          key={f.n}
          style={{ "--fc": f.color, transitionDelay: `${i * 110}ms` }}
        >
          <div className="tree-dot" />
          <div className="tree-branch" />
          <div className="tree-content">
            <div className="tree-head">
              <span className="tree-icon">{f.icon}</span>
              <span className="tree-num">{f.n}</span>
            </div>
            <h3 className="tree-title">{f.title}</h3>
            <p className="tree-desc">{f.desc}</p>
            <div className="tree-chips">
              {f.chips.map((c) => (
                <span className="chip" key={c}>
                  {c}
                </span>
              ))}
            </div>
          </div>
        </div>
      ))}
    </div>
  );
}
