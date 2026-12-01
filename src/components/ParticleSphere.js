"use client";

import { useEffect, useRef } from "react";

/*
 * Nucleus: 3D particle sphere on a lightweight HTML5 canvas.
 * Motion.dev-style fine grain: ~2400 tiny dots + sparse glowing "stars"
 * + a bright band locked to the sphere that sweeps as it rotates.
 * Pure requestAnimationFrame — no 3D library. All heavy data is
 * precomputed once; the per-frame loop is cheap math + fillRect/drawImage.
 */

const N = 2400;
const GOLDEN_ANGLE = Math.PI * (3 - Math.sqrt(5));
const TILT_X = 0.38;

// palette (spec colours)
const COLORS = ["#00e599", "#06b6d4", "#7c3aed"]; // emerald, cyan, violet
const RGB = ["0,229,153", "6,182,212", "124,58,237"];

// ----- precomputed point data (module scope, deterministic) -----
const PTS = new Float32Array(N * 3);
const SIZE_BASE = new Float32Array(N);
const ALPHA0 = new Float32Array(N);
const PHASE = new Float32Array(N);
const GLOW = new Uint8Array(N);
const COLOR_LISTS = [[], [], []];
const GLOW_LIST = [];

// band plane (locked to the sphere body -> sweeps as the sphere rotates)
const BN = (() => {
  const v = [0.45, 0.84, 0.3];
  const l = Math.hypot(v[0], v[1], v[2]);
  return [v[0] / l, v[1] / l, v[2] / l];
})();

const hash = (i) => {
  let x = (i + 1) * 2654435761;
  x ^= x >>> 15;
  x = (x * 2246822519) >>> 0;
  x ^= x >>> 13;
  return (x >>> 0) / 4294967296;
};

for (let i = 0; i < N; i++) {
  const y = 1 - (i / (N - 1)) * 2;
  const r = Math.sqrt(1 - y * y);
  const th = GOLDEN_ANGLE * i;
  const x = Math.cos(th) * r;
  const z = Math.sin(th) * r;
  PTS[i * 3] = x;
  PTS[i * 3 + 1] = y;
  PTS[i * 3 + 2] = z;

  const ci = y > 0.38 ? 2 : y < -0.38 ? 0 : 1;
  COLOR_LISTS[ci].push(i);

  // sparse glow stars (~7%)
  const isGlow = i % 14 === 3;
  GLOW[i] = isGlow ? 1 : 0;
  if (isGlow) GLOW_LIST.push(i);

  SIZE_BASE[i] = 0.72 + hash(i) * 0.55;
  PHASE[i] = hash(i + 9991) * Math.PI * 2;

  // bright band: boost alpha near the body-space band plane
  const bn = x * BN[0] + y * BN[1] + z * BN[2];
  const boost = 1 + 1.15 * Math.exp(-(bn * bn) / 0.03);
  ALPHA0[i] = Math.min(0.92, (0.12 + 0.3 * boost) * (0.85 + 0.3 * hash(i + 77)));
}

/* soft radial glow sprite — drawn once, blitted for glow stars (fast) */
function makeSprite(rgb, size) {
  const c = document.createElement("canvas");
  c.width = c.height = size;
  const g = c.getContext("2d");
  const grd = g.createRadialGradient(size / 2, size / 2, 0, size / 2, size / 2, size / 2);
  grd.addColorStop(0, `rgba(${rgb},0.9)`);
  grd.addColorStop(0.22, `rgba(${rgb},0.34)`);
  grd.addColorStop(0.55, `rgba(${rgb},0.1)`);
  grd.addColorStop(1, `rgba(${rgb},0)`);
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

    const sprites = RGB.map((rgb) => makeSprite(rgb, 64));

    let rafId = 0;
    let rotY = 0;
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
      R = Math.min(W, H) * 0.42;
    };

    const drawFrame = (time) => {
      const cx = W / 2;
      const cy = H / 2;

      ctx.clearRect(0, 0, W, H);

      // ambient halo behind the sphere
      const halo = ctx.createRadialGradient(cx, cy, R * 0.2, cx, cy, R * 1.3);
      halo.addColorStop(0, "rgba(6,182,212,0.10)");
      halo.addColorStop(0.6, "rgba(96,110,240,0.05)");
      halo.addColorStop(1, "rgba(124,58,237,0)");
      ctx.fillStyle = halo;
      ctx.beginPath();
      ctx.arc(cx, cy, R * 1.3, 0, Math.PI * 2);
      ctx.fill();

      const cosY = Math.cos(rotY);
      const sinY = Math.sin(rotY);
      const dotScale = R / 100;

      // ----- tiny dots, batched per colour (one fillStyle switch each) -----
      for (let c = 0; c < 3; c++) {
        ctx.fillStyle = COLORS[c];
        const list = COLOR_LISTS[c];
        for (let k = 0; k < list.length; k++) {
          const i = list[k];
          const x = PTS[i * 3];
          const y = PTS[i * 3 + 1];
          const z = PTS[i * 3 + 2];

          const x1 = x * cosY + z * sinY;
          const z1 = -x * sinY + z * cosY;
          const y2 = y * cosX - z1 * sinX;
          const z2 = y * sinX + z1 * cosX;

          const f = (z2 + 1) / 2;
          const rad = SIZE_BASE[i] * (0.5 + 0.85 * f) * dotScale;
          ctx.globalAlpha = Math.min(1, ALPHA0[i] * (0.2 + 0.85 * f));
          ctx.fillRect(
            Math.round(cx + x1 * R - rad * 0.5),
            Math.round(cy + y2 * R - rad * 0.5),
            Math.max(1, rad),
            Math.max(1, rad)
          );
        }
      }

      // ----- glow stars: soft sprite halo + tiny twinkle -----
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
        if (f < 0.3) continue;
        const tw = 0.82 + 0.18 * Math.sin(time * 0.0016 + PHASE[i]);
        const s = SIZE_BASE[i] * (4.2 + 6.5 * f) * dotScale * 2.2;
        const ci = y > 0.38 ? 2 : y < -0.38 ? 0 : 1;
        ctx.globalAlpha = Math.min(1, (0.22 + 0.6 * f) * tw);
        ctx.drawImage(sprites[ci], cx + x1 * R - s / 2, cy + y2 * R - s / 2, s, s);
      }

      ctx.globalAlpha = 1;
    };

    const loop = (time) => {
      rotY += 0.0035;
      drawFrame(time);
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
