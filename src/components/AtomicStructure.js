"use client";

import { motion } from "motion/react";
import ParticleSphere from "./ParticleSphere";

/*
 * Hero visual: the motion.dev-style white particle sphere on a soft dark
 * cosmos disc (so white grain pops in both themes), with a small centered
 * "AI Agent" badge. Everything heavy lives in ParticleSphere (canvas);
 * this wrapper only does one Motion entrance.
 */

export default function AtomicStructure() {
  return (
    <motion.div
      className="atom-stage"
      aria-hidden="true"
      initial={{ opacity: 0, scale: 0.92 }}
      animate={{ opacity: 1, scale: 1 }}
      transition={{ duration: 0.9, ease: "easeOut" }}
    >
      {/* dark cosmos disc — motion.dev-style night sky behind the white sphere */}
      <div className="atom-cosmos" />

      <div className="atom-nucleus">
        <ParticleSphere />
        <span className="nucleus-badge">AI Agent</span>
      </div>
    </motion.div>
  );
}
