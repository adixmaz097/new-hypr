"use client";

import { motion } from "motion/react";

/*
 * Scroll-reveal wrapper (Motion / framer-motion): content fades and slides
 * up once as it enters the viewport. Transform + opacity only.
 */
export default function Reveal({ children, delay = 0, y = 22, className }) {
  return (
    <motion.div
      className={className}
      initial={{ opacity: 0, y }}
      whileInView={{ opacity: 1, y: 0 }}
      viewport={{ once: true, margin: "-60px" }}
      transition={{ duration: 0.55, ease: "easeOut", delay }}
    >
      {children}
    </motion.div>
  );
}
