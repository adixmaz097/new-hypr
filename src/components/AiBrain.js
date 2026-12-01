"use client";

import { useEffect, useRef } from "react";
import anime from "animejs";

/* deterministic PRNG so the brain mesh is identical on every render */
function mulberry32(seed) {
  let a = seed;
  return function () {
    a |= 0;
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}

const VW = 1100;
const VH = 720;

function buildBrain() {
  const rnd = mulberry32(20261201);
  const nodes = [];

  const inEllipse = (x, y, cx, cy, rx, ry) =>
    ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1;

  // sample neurons inside a brain-ish silhouette (two lobes + cerebellum + stem)
  let guard = 0;
  while (nodes.length < 110 && guard++ < 6000) {
    const x = rnd() * 2.5 - 1.25;
    const y = rnd() * 2.3 - 1.1;
    const left = inEllipse(x, y, -0.44, -0.12, 0.68, 0.7);
    const right = inEllipse(x, y, 0.44, -0.12, 0.68, 0.7);
    const cere = inEllipse(x, y, 0, 0.66, 0.42, 0.26);
    const stem = Math.abs(x) < 0.13 && y > 0.45 && y < 0.98;
    const fissure = Math.abs(x) < 0.075 && y < 0.35; // central gap between lobes
    if ((left || right || cere || stem) && !fissure) {
      nodes.push({
        x: VW / 2 + x * (VW * 0.33),
        y: VH / 2 + y * (VH * 0.33),
        hub: rnd() > 0.82,
      });
    }
  }

  // connect each neuron to its nearest neighbours (synapses)
  const edges = [];
  const seen = new Set();
  nodes.forEach((n, i) => {
    const near = nodes
      .map((m, j) => ({ j, d: (m.x - n.x) ** 2 + (m.y - n.y) ** 2 }))
      .filter((o) => o.j !== i)
      .sort((a, b) => a.d - b.d)
      .slice(0, 3);
    near.forEach(({ j }) => {
      const key = i < j ? `${i}-${j}` : `${j}-${i}`;
      if (!seen.has(key)) {
        seen.add(key);
        edges.push([i, j]);
      }
    });
  });

  return { nodes, edges };
}

const BRAIN = buildBrain();

/* pick synapses that will carry travelling signal pulses */
const SIGNAL_EDGES = [];
{
  const rnd = mulberry32(777);
  const used = new Set();
  while (SIGNAL_EDGES.length < 16 && used.size < BRAIN.edges.length) {
    const k = Math.floor(rnd() * BRAIN.edges.length);
    if (!used.has(k)) {
      used.add(k);
      SIGNAL_EDGES.push(k);
    }
  }
}

export default function AiBrain() {
  const ref = useRef(null);

  useEffect(() => {
    const root = ref.current;
    if (!root) return;

    const q = (sel) => Array.from(root.querySelectorAll(sel));

    // 1. neurons twinkle in waves
    const twinkle = anime({
      targets: q(".ai-node"),
      opacity: [0.22, 1],
      scale: [1, 1.45],
      duration: 1500,
      delay: anime.stagger(110, { from: "center" }),
      direction: "alternate",
      loop: true,
      easing: "easeInOutSine",
      autoplay: true,
    });

    // 2. hub neurons glow stronger
    const hubs = anime({
      targets: q(".ai-halo"),
      opacity: [0.15, 0.55],
      scale: [1, 1.8],
      duration: 2200,
      delay: anime.stagger(260),
      direction: "alternate",
      loop: true,
      easing: "easeInOutSine",
    });

    // 3. travelling signals — dash pulses racing along synapses
    const signals = q(".ai-signal").map((line, idx) => {
      const len = line.getTotalLength ? line.getTotalLength() : 300;
      line.style.strokeDasharray = `26 ${len}`;
      return anime({
        targets: line,
        strokeDashoffset: [len, -26],
        duration: 1400 + (idx % 5) * 420,
        delay: anime.stagger(180),
        loop: true,
        easing: "linear",
      });
    });

    // 4. slow breathing drift of the whole brain
    const drift = anime({
      targets: root.querySelector(".ai-group"),
      translateY: [-9, 9],
      translateX: [-5, 5],
      duration: 6400,
      direction: "alternate",
      loop: true,
      easing: "easeInOutSine",
    });

    return () => {
      twinkle.pause();
      hubs.pause();
      drift.pause();
      signals.forEach((a) => a.pause());
    };
  }, []);

  return (
    <div className="ai-brain" ref={ref} aria-hidden="true">
      <svg viewBox={`0 0 ${VW} ${VH}`} preserveAspectRatio="xMidYMid meet">
        <defs>
          <linearGradient id="aiGrad" x1="0" y1="0" x2="1" y2="1">
            <stop offset="0%" stopColor="var(--cyan)" />
            <stop offset="55%" stopColor="var(--accent)" />
            <stop offset="100%" stopColor="var(--violet)" />
          </linearGradient>
          <radialGradient id="aiNode">
            <stop offset="0%" stopColor="var(--cyan)" />
            <stop offset="100%" stopColor="var(--accent)" />
          </radialGradient>
        </defs>

        <g className="ai-group">
          {/* synapses */}
          <g className="ai-edges">
            {BRAIN.edges.map(([i, j], k) => (
              <line
                className="ai-edge"
                key={k}
                x1={BRAIN.nodes[i].x}
                y1={BRAIN.nodes[i].y}
                x2={BRAIN.nodes[j].x}
                y2={BRAIN.nodes[j].y}
              />
            ))}
          </g>

          {/* travelling signal overlays on selected synapses */}
          <g className="ai-signals">
            {SIGNAL_EDGES.map((k) => {
              const [i, j] = BRAIN.edges[k];
              return (
                <line
                  className="ai-signal"
                  key={k}
                  x1={BRAIN.nodes[i].x}
                  y1={BRAIN.nodes[i].y}
                  x2={BRAIN.nodes[j].x}
                  y2={BRAIN.nodes[j].y}
                />
              );
            })}
          </g>

          {/* neurons */}
          <g className="ai-nodes">
            {BRAIN.nodes.map((n, k) =>
              n.hub ? (
                <g key={k}>
                  <circle className="ai-halo" cx={n.x} cy={n.y} r="12" />
                  <circle className="ai-node ai-node-hub" cx={n.x} cy={n.y} r="5.2" />
                </g>
              ) : (
                <circle className="ai-node" key={k} cx={n.x} cy={n.y} r="3.4" />
              )
            )}
          </g>
        </g>
      </svg>
    </div>
  );
}
