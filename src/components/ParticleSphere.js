"use client";

import { useEffect, useRef } from "react";

/*
 * Motion.dev-hero-style particle sphere, white edition.
 * ~3200 fine grain dots + ~220 scattered dust motes + sparse glowing stars
 * + a bright band locked to the sphere body that sweeps as it rotates.
 * Smooth time-based rotation (dt-driven, display-rate independent).
 * Pure HTML5 canvas — no 3D library. Heavy data precomputed once;
 * per-frame work is cheap math + batched fillRect/drawImage.
 */

const N = 3200;
const DUST = 220;
const TOTAL = N + DUST;
const GOLDEN_ANGLE = Math.PI * (3 - Math.sqrt(5));
const TILT_X = 0.32;
const ROT_SPEED = (Math.PI * 2) / 48; // one slow, smooth lap every 48s

const PTS = new Float32Array(TOTAL * 3);
const SIZE_BASE = new Float32Array(TOTAL);
const ALPHA0 = new Float32Array(TOTAL);
const PHASE = new Float32Array(TOTAL);
const GLOW_LIST = [];

const hash = (i) => {
  let x = (i + 1) * 2654435761;
  x ^= x >>> 15;
  x = (x * 2246822519) >>> 0;
  x ^= x >>> 13;
  return (x >>> 0) / 4294967296;
};

// bright band plane, locked to the sphere body (sweeps as the sphere rotates)
const BN = (() => {
  const v = [0.42, 0.86, 0.28];
  const l = Math.hypot(v[0], v[1], v[2]);
  return [v[0] / l, v[1] / l, v[2] / l];
})();

for (let i = 0; i < TOTAL; i++) {
  let x, y, z, r3;
  if (i < N) {
    // Fibonacci sphere
    y = 1 - (i / (N - 1)) * 2;
    r3 = Math.sqrt(1 - y * y);
    const th = GOLDEN_ANGLE * i;
    x = Math.cos(th) * r3;
    z = Math.sin(th) * r3;
  } else {
    // dust motes: thin scattered shell just outside the sphere
    y = 2 * hash(i) - 1;
    const th = hash(i + 31) * Math.PI * 2;
    r3 = Math.sqrt(1 - y * y);
    const rad = 1.03 + hash(i + 61) * 0.26;
    x = Math.cos(th) * r3 * rad;
    z = Math.sin(th) * r3 * rad;
    y *= rad;
  }
  PTS[i * 3] = x;
  PTS[i * 3 + 1] = y;
  PTS[i * 3 + 2] = z;

  SIZE_BASE[i] = 0.62 + hash(i) * 0.78;
  PHASE[i] = hash(i + 9991) * Math.PI * 2;

  const bn = x * BN[0] + y * BN[1] + z * BN[2];
  const boost = 1 + 1.15 * Math.exp(-(bn * bn) / 0.03);
  if (i < N) {
    ALPHA0[i] = Math.min(0.95, (0.14 + 0.34 * boost) * (0.82 + 0.36 * hash(i + 77)));
    if (i % 17 === 5) GLOW_LIST.push(i); // sparse glow stars (~6%)
  } else {
    ALPHA0[i] = 0.05 + 0.16 * hash(i + 55); // dust: faint
  }
}

/* soft radial glow sprite — drawn once, blitted for glow stars (fast) */
function makeSprite(size) {
  const c = document.createElement("canvas");
  c.width = c.height = size;
  const g = c.getContext("2d");
  const grd = g.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
  grd.addColorStop(0, "rgba(255,255,255,0.95)");
  grd.addColorStop(0.2, "rgba(220,235,255,0.38)");
  grd.addColorStop(0.55, "rgba(190,215,255,0.12)");
  grd.addColorStop(1, "rgba(180,210,255,0)");
  g.fillStyle = grd;
  g.fillRect(0, 0, size, size);
  return c;
}

export default function ParticleSphere() {
  const canvasRef = useRef(null);

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return undefined;
    const ctx = canvas.getContext("2d");
    if (!ctx) return undefined;

    const sprite = makeSprite(64);

    let rafId = 0;
    let rotY = 0;
    let last = performance.now();
    let W = 0;
    let H = 0;
    let R = 100;

    const cosX = Math.cos(TILT_X);
    const sinX = Math.sin(TILT_X);

    const resize = () => {
      const rect = canvas.getBoundingClientRect();
      const dpr = Math.min(window.devicePixelRatio || 1, 2);
      W = rect.width;
      H = rect.height;
      canvas.width = Math.max(1, Math.round(W * dpr));
      canvas.height = Math.max(1, Math.round(H * dpr));
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
      R = Math.min(W, H) * 0.46;
    };

    const drawFrame = (time) => {
      const cx = W / 2;
      const cy = H / 2;

      ctx.clearRect(0, 0, W, H);

      // soft cool atmosphere behind the sphere
      const halo = ctx.createRadialGradient(cx, cy, R * 0.35, cx, cy, R * 1.35);
      halo.addColorStop(0, "rgba(150,180,255,0.12)");
      halo.addColorStop(0.62, "rgba(120,150,255,0.05)");
      halo.addColorStop(1, "rgba(110,140,255,0)");
      ctx.fillStyle = halo;
      ctx.beginPath();
      ctx.arc(cx, cy, R * 1.35, 0, Math.PI * 2);
      ctx.fill();

      const cosY = Math.cos(rotY);
      const sinY = Math.sin(rotY);
      const dotScale = R / 110;

      // ----- fine grain: one fillStyle, per-dot depth alpha (fast) -----
      ctx.fillStyle = "#ffffff";
      for (let i = 0; i < TOTAL; i++) {
        const x = PTS[i * 3];
        const y = PTS[i * 3 + 1];
        const z = PTS[i * 3 + 2];

        const x1 = x * cosY + z * sinY;
        const z1 = -x * sinY + z * cosY;
        const y2 = y * cosX - z1 * sinX;
        const z2 = y * sinX + z1 * cosX;

        const f = (z2 + 1) / 2;
        const rad = SIZE_BASE[i] * (0.5 + 0.85 * f) * dotScale;
        ctx.globalAlpha = Math.min(1, ALPHA0[i] * (0.16 + 0.88 * f));
        ctx.fillRect(
          Math.round(cx + x1 * R - rad * 0.5),
          Math.round(cy + y2 * R - rad * 0.5),
          Math.max(1, rad),
          Math.max(1, rad)
        );
      }

      // ----- glow stars: cached white sprite + subtle twinkle -----
      for (let k = 0; k < GLOW_LIST.length; k++) {
        const i = GLOW_LIST[k];
        const x = PTS[i * 3];
        const y = PTS[i * 3 + 1];
        const z = PTS[i * 3 + 2];

        const x1 = x * cosY + z * sinY;
        const z1 = -x * sinY + z * cosY;
        const y2 = y * cosX - z1 * sinX;
        const z2 = y * sinX + z1 * cosX;

        const f = (z2 + 1) / 2;
        if (f < 0.32) continue;
        const tw = 0.82 + 0.18 * Math.sin(time * 0.0015 + PHASE[i]);
        const s = SIZE_BASE[i] * (4.5 + 7 * f) * dotScale * 2.2;
        ctx.globalAlpha = Math.min(1, (0.25 + 0.62 * f) * tw);
        ctx.drawImage(sprite, cx + x1 * R - s / 2, cy + y2 * R - s / 2, s, s);
      }

      ctx.globalAlpha = 1;
    };

    const loop = (now) => {
      const dt = Math.min(0.05, (now - last) / 1000);
      last = now;
      rotY += ROT_SPEED * dt; // smooth, frame-rate independent
      drawFrame(now);
      rafId = requestAnimationFrame(loop);
    };

    const ro = new ResizeObserver(() => {
      resize();
      drawFrame(performance.now());
    });
    ro.observe(canvas);
    resize();

    const mq = window.matchMedia("(prefers-reduced-motion: reduce)");
    if (mq.matches) {
      drawFrame(0);
    } else {
      rafId = requestAnimationFrame(loop);
    }

    return () => {
      cancelAnimationFrame(rafId);
      ro.disconnect();
    };
  }, []);

  return <canvas ref={canvasRef} className="sphere-canvas" aria-hidden="true" />;
}
