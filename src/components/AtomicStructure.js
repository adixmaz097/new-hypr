"use client";

import { motion } from "motion/react";
import ParticleSphere from "./ParticleSphere";

/* ---------- orbit data (per spec) ---------- */

const INNER_ELECTRONS = [
  {
    pos: "right",
    name: "HyprVector",
    sub: "Long-Term Memory",
    live: true,
    tip: "Cloud vector database with built-in AI embeddings.",
  },
  {
    pos: "left",
    name: "Valkey",
    sub: "Short-Term Memory",
    live: true,
    tip: "In-memory key-value cache & agent session store.",
  },
];

const OUTER_ELECTRONS = [
  {
    pos: "right",
    name: "Web-RAG Search",
    sub: "Coming Soon",
    tip: "Real-time web retrieval for grounded answers.",
  },
  {
    pos: "top",
    name: "Auth & API Keys",
    sub: "Coming Soon",
    tip: "One-link Bearer keys with per-user isolation.",
  },
  {
    pos: "left",
    name: "Neuro-Symbolic",
    sub: "Controller · Soon",
    tip: "Reasoning controller blending logic and vectors.",
  },
  {
    pos: "bottom",
    name: "Code Sandbox",
    sub: "Runner · Soon",
    tip: "Secure runner for agent-generated code.",
  },
];

function Electron({ pos, name, sub, live, tip }) {
  return (
    <div className={`electron electron-${pos}`}>
      {/* counter-rotation keeps the pill upright while orbiting */}
      <div className="electron-counter">
        <div className="electron-upright">
          {/* glowing dot sitting exactly on the orbit ring */}
          <span className="electron-dot" />
          <motion.div
            className="pill"
            whileHover={{ scale: 1.06 }}
            transition={{ type: "spring", stiffness: 320, damping: 18 }}
          >
            <div className="pill-row">
              <strong className="pill-name">{name}</strong>
              {live ? (
                <span className="pill-live">
                  <span className="pill-live-dot" />
                  LIVE
                </span>
              ) : null}
            </div>
            <span className="pill-sub">{sub}</span>
            <span className="pill-tip">{tip}</span>
          </motion.div>
        </div>
      </div>
    </div>
  );
}

export default function AtomicStructure() {
  return (
    <motion.div
      className="atom-stage"
      aria-hidden="true"
      initial={{ opacity: 0, scale: 0.9 }}
      animate={{ opacity: 1, scale: 1 }}
      transition={{ duration: 0.9, ease: "easeOut" }}
    >
      <div className="atom-3d">
        {/* ---------- inner orbit — 2 LIVE electrons, 180deg apart, 18s ---------- */}
        <div className="orbit-tilt orbit-tilt-inner">
          <div className="orbit-ring orbit-ring-inner">
            {INNER_ELECTRONS.map((e) => (
              <Electron key={e.name} {...e} />
            ))}
          </div>
        </div>

        {/* ---------- outer orbit — 4 COMING SOON electrons at 90deg, 28s reverse ---------- */}
        <div className="orbit-tilt orbit-tilt-outer">
          <div className="orbit-ring orbit-ring-outer">
            {OUTER_ELECTRONS.map((e) => (
              <Electron key={e.name} {...e} />
            ))}
          </div>
        </div>

        {/* ---------- center nucleus — 3D particle sphere + "AI Agent" badge ---------- */}
        <div className="atom-nucleus">
          <ParticleSphere />
          <span className="nucleus-badge">AI Agent</span>
        </div>
      </div>
    </motion.div>
  );
}
