"use client";

import { useEffect, useRef } from "react";

/* ~900 glowing 3D dots on a rotating Fibonacci sphere — plain HTML5 canvas,
   no 3D library, requestAnimationFrame only, cleaned up on unmount. */

const N = 900;
const GOLDEN_ANGLE = Math.PI * (3 - Math.sqrt(5));

const POINTS = (() => {
  const pts = new Array(N);
  for (let i = 0; i < N; i++) {
    const y = 1 - (i / (N - 1)) * 2;
    const r = Math.sqrt(Math.max(0, 1 - y * y));
    const theta = GOLDEN_ANGLE * i;
    pts[i] = { x: Math.cos(theta) * r, y, z: Math.sin(theta) * r };
  }
  return pts;
})();

/* latitude gradient: violet (bottom) -> emerald (mid) -> cyan (top) */
const COLORS = POINTS.map((p) => {
  const t = (p.y + 1) / 2;
  if (t < 0.5) {
    const k = t * 2;
    return [124 + (0 - 124) * k, 58 + (229 - 58) * k, 237 + (153 - 237) * k];
  }
  const k = (t - 0.5) * 2;
  return [0 + (6 - 0) * k, 229 + (182 - 229) * k, 153 + (212 - 153) * k];
});

export default function ParticleSphere() {
  const canvasRef = useRef(null);

  useEffect(() => {
    const canvas = canvasRef.current;
    if (!canvas) return;
    const ctx = canvas.getContext("2d");
    if (!ctx) return;

    const dpr = Math.min(window.devicePixelRatio || 1, 2);
    let raf = 0;
    let rotY = 0;

    function resize() {
      const rect = canvas.getBoundingClientRect();
      canvas.width = Math.max(1, Math.round(rect.width * dpr));
      canvas.height = Math.max(1, Math.round(rect.height * dpr));
    }
    resize();
    const ro = new ResizeObserver(resize);
    ro.observe(canvas);

    const tiltX = 0.38;
    const cosX = Math.cos(tiltX);
    const sinX = Math.sin(tiltX);
    const reduceMotion =
      typeof window.matchMedia === "function" &&
      window.matchMedia("(prefers-reduced-motion: reduce)").matches;

    function draw() {
      const w = canvas.width;
      const h = canvas.height;
      const cx = w / 2;
      const cy = h / 2;
      const R = Math.min(w, h) * 0.42;

      ctx.clearRect(0, 0, w, h);

      const cosY = Math.cos(rotY);
      const sinY = Math.sin(rotY);

      for (let i = 0; i < N; i++) {
        const p = POINTS[i];

        // rotate around Y, then tilt around X
        const x = p.x * cosY + p.z * sinY;
        const z = -p.x * sinY + p.z * cosY;
        const y2 = p.y * cosX - z * sinX;
        const z2 = p.y * sinX + z * cosX;

        const f = (z2 + 1) / 2; // 0 = far, 1 = near
        const s = 0.8 + 0.2 * f; // subtle perspective
        const px = cx + x * R * s;
        const py = cy + y2 * R * s;
        const rad = (0.012 + 0.026 * f) * R;
        const alpha = 0.28 + 0.72 * f;

        const c = COLORS[i];
        const rgb = `${c[0] | 0},${c[1] | 0},${c[2] | 0}`;

        // soft glow only for the brightest near-side dots (keeps 60fps)
        if (f > 0.72) {
          ctx.beginPath();
          ctx.fillStyle = `rgba(${rgb},${(alpha * 0.22).toFixed(3)})`;
          ctx.arc(px, py, rad * 2.4, 0, Math.PI * 2);
          ctx.fill();
        }

        ctx.beginPath();
        ctx.fillStyle = `rgba(${rgb},${alpha.toFixed(3)})`;
        ctx.arc(px, py, rad, 0, Math.PI * 2);
        ctx.fill();
      }
    }

    function loop() {
      rotY += 0.005;
      draw();
      raf = requestAnimationFrame(loop);
    }

    if (reduceMotion) {
      draw();
    } else {
      raf = requestAnimationFrame(loop);
    }

    return () => {
      cancelAnimationFrame(raf);
      ro.disconnect();
    };
  }, []);

  return <canvas ref={canvasRef} className="sphere-canvas" aria-hidden="true" />;
}
