"use client";

import { useEffect, useRef } from "react";
import { motion } from "motion/react";
import ParticleSphere from "./ParticleSphere";

/*
 * Atomic hero: small white particle-sphere nucleus on a dark cosmos disc,
 * two tilted orbit rings with feature pills pinned on glowing dots,
 * real 3D motion via per-frame perspective projection + depth sorting
 * (the motion.dev technique), smooth hover brake. Per-frame work:
 * a few multiplications + 6 transform writes. No 3D library.
 */

const DEG = Math.PI / 180;

/* viewBox units: stage is a 1000x1000 square, center (500,500) */
const P = 1600; // perspective distance

const ORBITS = [
  {
    tiltX: 64 * DEG,
    tiltZ: -20 * DEG,
    radius: 290,
    speed: (2 * Math.PI) / 18, // full lap in 18s
    dir: 1,
    electrons: [
      {
        phase: 0,
        name: "HyprVector",
        sub: "Long-Term Memory",
        tip: "Cloud vector database with built-in AI embeddings.",
      },
      {
        phase: Math.PI,
        name: "Valkey",
        sub: "Short-Term Memory",
        tip: "In-memory key-value cache & agent session store.",
      },
    ],
  },
  {
    tiltX: 62 * DEG,
    tiltZ: 44 * DEG,
    radius: 355,
    speed: (2 * Math.PI) / 28, // full lap in 28s, reverse
    dir: -1,
    electrons: [
      {
        phase: 0,
        name: "Web-RAG Search",
        sub: "Coming Soon",
        tip: "Real-time web retrieval for grounded answers.",
      },
      {
        phase: 90 * DEG,
        name: "Auth & API Keys",
        sub: "Coming Soon",
        tip: "One-link Bearer keys with per-user isolation.",
      },
      {
        phase: 180 * DEG,
        name: "Neuro-Symbolic",
        sub: "Controller · Soon",
        tip: "Reasoning controller blending logic and vectors.",
      },
      {
        phase: 270 * DEG,
        name: "Code Sandbox",
        sub: "Runner · Soon",
        tip: "Secure runner for agent-generated code.",
      },
    ],
  },
];

/* point on orbit circle -> tilted 3D -> perspective projection (viewBox units) */
function project(theta, orbit) {
  const x = Math.cos(theta) * orbit.radius;
  const y = Math.sin(theta) * orbit.radius;

  // rotateZ(tiltZ) then rotateX(tiltX)
  const cZ = Math.cos(orbit.tiltZ);
  const sZ = Math.sin(orbit.tiltZ);
  const cX = Math.cos(orbit.tiltX);
  const sX = Math.sin(orbit.tiltX);

  const x1 = x * cZ - y * sZ;
  const y1 = x * sZ + y * cZ;
  const y2 = y1 * cX;
  const z2 = y1 * sX;

  const s = P / (P - z2);
  return {
    x: 500 + x1 * s,
    y: 500 + y2 * s,
    s, // perspective scale
    f: Math.min(1, Math.max(0, (z2 / orbit.radius + 1) / 2)), // 0 back -> 1 front
  };
}

function ringPath(orbit) {
  let d = "";
  for (let i = 0; i <= 128; i++) {
    const p = project((i / 128) * Math.PI * 2, orbit);
    d += `${i === 0 ? "M" : "L"}${p.x.toFixed(1)},${p.y.toFixed(1)}`;
  }
  return `${d}Z`;
}

function Electron({ el, name, sub, tip }) {
  return (
    <div className="electron3d" ref={el}>
      {/* glowing dot exactly on the orbit path */}
      <span className="electron-dot" />
      <motion.div
        className="pill"
        whileHover={{ scale: 1.06 }}
        transition={{ type: "spring", stiffness: 320, damping: 18 }}
      >
        <div className="pill-row">
          <strong className="pill-name">{name}</strong>
        </div>
        <span className="pill-sub">
          {sub.split(/(Coming Soon|Soon)/g).map((part, i) =>
            part === "Coming Soon" || part === "Soon" ? (
              <span key={i} className="pill-soon">
                {part}
              </span>
            ) : (
              part
            )
          )}
        </span>
        <span className="pill-tip">{tip}</span>
      </motion.div>
    </div>
  );
}

export default function AtomicStructure() {
  const stageRef = useRef(null);
  const wrapperRefs = useRef([]);

  useEffect(() => {
    const stage = stageRef.current;
    if (!stage) return undefined;

    const flat = [];
    ORBITS.forEach((orbit, oi) => {
      orbit.electrons.forEach((e, ei) => {
        flat.push({ orbit, e, el: wrapperRefs.current[oi === 0 ? ei : 2 + ei] });
      });
    });

    let size = stage.clientWidth || 560;
    let rafId = 0;
    let angleTime = 0;
    let last = performance.now();
    let speed = 1;
    const target = { current: 1 };

    const applyPositions = () => {
      const k = size / 1000;
      flat.forEach(({ orbit, e, el }) => {
        if (!el) return;
        const p = project(e.phase + orbit.dir * orbit.speed * angleTime, orbit);
        const sc = (0.86 + 0.22 * p.f) * (p.s * 0.55 + 0.45);
        el.style.transform =
          `translate(${(p.x * k).toFixed(1)}px, ${(p.y * k).toFixed(1)}px) ` +
          `translate(-50%, -50%) scale(${sc.toFixed(3)})`;
        // write opacity/z-index only on change — avoids per-frame style thrash
        const op = p.f > 0.5 ? "1" : "0.82";
        const z = p.f > 0.5 ? "30" : "15";
        if (el._op !== op) {
          el.style.opacity = op;
          el._op = op;
        }
        if (el._z !== z) {
          el.style.zIndex = z;
          el._z = z;
        }
      });
    };

    const loop = (now) => {
      const dt = Math.min(0.05, (now - last) / 1000);
      last = now;
      speed += (target.current - speed) * Math.min(1, dt * 4.5); // smooth hover brake
      angleTime += dt * speed;
      applyPositions();
      rafId = requestAnimationFrame(loop);
    };

    const ro = new ResizeObserver(() => {
      size = stage.clientWidth || size;
      applyPositions();
    });
    ro.observe(stage);

    const onEnter = () => {
      target.current = 0;
    };
    const onLeave = () => {
      target.current = 1;
    };
    stage.addEventListener("mouseenter", onEnter);
    stage.addEventListener("mouseleave", onLeave);

    const mq = window.matchMedia("(prefers-reduced-motion: reduce)");
    if (mq.matches) {
      applyPositions();
    } else {
      rafId = requestAnimationFrame(loop);
    }

    return () => {
      cancelAnimationFrame(rafId);
      ro.disconnect();
      stage.removeEventListener("mouseenter", onEnter);
      stage.removeEventListener("mouseleave", onLeave);
    };
  }, []);

  return (
    <motion.div
      ref={stageRef}
      className="atom-stage"
      aria-hidden="true"
      initial={{ opacity: 0, scale: 0.92 }}
      animate={{ opacity: 1, scale: 1 }}
      transition={{ duration: 0.9, ease: "easeOut" }}
    >
      {/* glowing orbit rings — theme-colored (white on dark, black on light) */}
      <svg className="atom-rings" viewBox="0 0 1000 1000" fill="none">
        {ORBITS.map((orbit, i) => (
          <g key={i}>
            {/* halo layer = glow without filters */}
            <path className="ring-halo" d={ringPath(orbit)} />
            <path className="ring-core" d={ringPath(orbit)} />
          </g>
        ))}
      </svg>

      {/* electrons: dot pinned on the ring + upright pill hanging below */}
      {ORBITS.map((orbit, oi) =>
        orbit.electrons.map((e, ei) => (
          <Electron
            key={e.name}
            el={(node) => {
              wrapperRefs.current[oi === 0 ? ei : 2 + ei] = node;
            }}
            {...e}
          />
        ))
      )}

      {/* title above the whole structure */}
      <div className="atom-title">AI Agent</div>

      {/* center nucleus: small golden particle sphere (transparent) + badge */}
      <div className="atom-nucleus">
        <ParticleSphere />
        <span className="nucleus-badge">LLM</span>
      </div>
    </motion.div>
  );
}
