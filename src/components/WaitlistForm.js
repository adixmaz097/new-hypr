"use client";

import { useState } from "react";

export default function WaitlistForm() {
  const [email, setEmail] = useState("");
  const [done, setDone] = useState(false);

  function submit(e) {
    e.preventDefault();
    if (!/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email)) return;
    setDone(true);
  }

  if (done) {
    return (
      <div>
        <div className="badge badge-soon" style={{ textTransform: "none", letterSpacing: "0.02em" }}>
          ✓ You&apos;re on the waitlist — we&apos;ll email {email}
        </div>
        <p className="waitlist-note">Managed Valkey opens in early access soon.</p>
      </div>
    );
  }

  return (
    <form className="waitlist-wrap" onSubmit={submit}>
      <div className="waitlist">
        <input
          className="input"
          type="email"
          required
          placeholder="you@company.com"
          value={email}
          onChange={(e) => setEmail(e.target.value)}
          aria-label="Email for Managed Valkey waitlist"
        />
        <button className="btn btn-primary" type="submit">
          Join Waitlist
        </button>
      </div>
      <p className="waitlist-note">Be first in line when Managed Valkey opens. No spam, ever.</p>
    </form>
  );
}
