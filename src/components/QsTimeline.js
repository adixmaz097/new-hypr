"use client";

import { useEffect, useRef } from "react";

const BENCH = [
  { value: "3.25ms", label: "Built-in Embed" },
  { value: "<20ms", label: "Live Search" },
  { value: "97.5%", label: "Recall@10" },
  { value: "174 MB", label: "RAM @ 1M Vectors" },
];

export default function QsTimeline() {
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
      { threshold: 0.25 }
    );
    io.observe(el);
    return () => io.disconnect();
  }, []);

  return (
    <div className="qs-right" ref={ref}>
      {/* perpendicular connector coming out of the code column */}
      <div className="qs-connector" />
      <div className="qs-spine">
        {BENCH.map((b, i) => (
          <div className="qs-item" key={b.label} style={{ transitionDelay: `${300 + i * 160}ms` }}>
            <span className="qs-dot" style={{ transitionDelay: `${350 + i * 160}ms` }} />
            <div className="qs-label">
              <span className="qs-value">{b.value}</span>
              <span className="qs-name">{b.label}</span>
            </div>
          </div>
        ))}
      </div>
    </div>
  );
}
