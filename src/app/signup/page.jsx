"use client";

import { useEffect, useState, Suspense } from "react";
import Link from "next/link";
import "../auth.css";

const ERRORS = {
  github_not_configured: "GitHub sign-in is not configured yet. Use email & password for now.",
  github_state: "GitHub sign-in could not be verified. Please try again.",
  github_exchange: "GitHub sign-in failed while exchanging credentials. Please try again.",
  github_profile: "Could not load your GitHub profile. Please try again.",
  github_account_too_new:
    "Brand-new GitHub accounts are not accepted to keep the free tier fair. Please sign up with email instead.",
};

function GithubIcon() {
  return (
    <svg viewBox="0 0 24 24" fill="currentColor" aria-hidden="true">
      <path d="M12 2C6.48 2 2 6.58 2 12.25c0 4.53 2.87 8.37 6.84 9.73.5.1.68-.22.68-.49 0-.24-.01-.87-.01-1.71-2.78.62-3.37-1.37-3.37-1.37-.45-1.18-1.11-1.5-1.11-1.5-.91-.63.07-.62.07-.62 1 .07 1.53 1.06 1.53 1.06.89 1.56 2.34 1.11 2.91.85.09-.66.35-1.11.63-1.37-2.22-.26-4.55-1.14-4.55-5.06 0-1.12.39-2.03 1.03-2.75-.1-.26-.45-1.3.1-2.71 0 0 .84-.28 2.75 1.05a9.4 9.4 0 0 1 5 0c1.91-1.33 2.75-1.05 2.75-1.05.55 1.41.2 2.45.1 2.71.64.72 1.03 1.63 1.03 2.75 0 3.93-2.34 4.79-4.57 5.05.36.32.68.94.68 1.9 0 1.37-.01 2.48-.01 2.82 0 .27.18.6.69.49A10.26 10.26 0 0 0 22 12.25C22 6.58 17.52 2 12 2z" />
    </svg>
  );
}

function SignupForm() {
  const [email, setEmail] = useState("");
  const [password, setPassword] = useState("");
  const [error, setError] = useState("");
  const [busy, setBusy] = useState(false);

  useEffect(() => {
    fetch("/api/auth/me", { cache: "no-store" })
      .then((r) => {
        if (r.ok) window.location.replace("/dashboard");
      })
      .catch(() => {});
  }, []);

  useEffect(() => {
    const code = new URLSearchParams(window.location.search).get("error");
    if (code && ERRORS[code]) setError(ERRORS[code]);
  }, []);

  async function submit(e) {
    e.preventDefault();
    setBusy(true);
    setError("");
    try {
      const res = await fetch("/api/auth/signup", {
        method: "POST",
        headers: { "Content-Type": "application/json" },
        body: JSON.stringify({ email, password }),
      });
      const data = await res.json().catch(() => ({}));
      if (res.ok) {
        window.location.replace("/dashboard");
        return;
      }
      setError(data.message || "Could not create the account.");
    } catch {
      setError("Something went wrong. Please try again.");
    }
    setBusy(false);
  }

  return (
    <main className="auth-page">
      <Link href="/" className="auth-top">
        <img src="/logo.png" alt="" />
        <span className="auth-wordmark">
          <span className="hv-white">Hypr</span>
          <span className="hv-grad">Vector</span>
        </span>
      </Link>

      <section className="auth-card">
        <h1 className="auth-title">Create your account</h1>
        <p className="auth-sub">
          25,000 vectors free. Collections + 1 API Link + 1 API Key. No credit card required.
        </p>

        {error ? <div className="auth-error">{error}</div> : null}

        <form className="auth-form" onSubmit={submit}>
          <div className="auth-field">
            <label htmlFor="signup-email">Email</label>
            <input
              id="signup-email"
              type="email"
              autoComplete="email"
              required
              value={email}
              onChange={(e) => setEmail(e.target.value)}
              placeholder="you@company.com"
            />
          </div>
          <div className="auth-field">
            <label htmlFor="signup-password">Password</label>
            <input
              id="signup-password"
              type="password"
              autoComplete="new-password"
              required
              minLength={8}
              value={password}
              onChange={(e) => setPassword(e.target.value)}
              placeholder="Minimum 8 characters"
            />
          </div>
          <button className="auth-btn" type="submit" disabled={busy}>
            {busy ? "Creating account…" : "Get Free API Key →"}
          </button>
        </form>

        <div className="auth-divider">or</div>

        <a className="auth-gh" href="/api/auth/github">
          <GithubIcon />
          Continue with GitHub
        </a>

        <p className="auth-foot">
          Already have an account? <Link href="/login">Sign in</Link>
        </p>
      </section>
    </main>
  );
}

export default function SignupPage() {
  return (
    <Suspense>
      <SignupForm />
    </Suspense>
  );
}
