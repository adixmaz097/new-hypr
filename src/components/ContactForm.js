"use client";

import { useState } from "react";

export default function ContactForm() {
  const [form, setForm] = useState({ name: "", email: "", subject: "General enquiry", message: "" });
  const [sent, setSent] = useState(false);
  const [busy, setBusy] = useState(false);

  function submit(e) {
    e.preventDefault();
    setBusy(true);
    // Demo submission — ready to wire to a real endpoint / helpdesk.
    setTimeout(() => {
      setBusy(false);
      setSent(true);
    }, 500);
  }

  if (sent) {
    return (
      <div className="contact-card contact-success">
        <div className="feature-icon" style={{ margin: "0 auto" }}>
          <svg width="22" height="22" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path d="M20 6 9 17l-5-5" />
          </svg>
        </div>
        <h3>
          Message sent — thanks, {form.name.split(" ")[0] || "friend"}<span className="grad-text">.</span>
        </h3>
        <p>
          Our team will reply to <strong style={{ color: "var(--text)" }}>{form.email}</strong> within
          1 business day. For urgent issues email{" "}
          <a href="mailto:support@hyprvector.com" style={{ color: "var(--accent)" }}>support@hyprvector.com</a>.
        </p>
      </div>
    );
  }

  return (
    <form className="contact-card" onSubmit={submit}>
      <div className="form-row">
        <div className="field">
          <label htmlFor="c-name">Your name</label>
          <input
            id="c-name"
            className="input"
            required
            placeholder="Ada Lovelace"
            value={form.name}
            onChange={(e) => setForm({ ...form, name: e.target.value })}
          />
        </div>
        <div className="field">
          <label htmlFor="c-email">Email</label>
          <input
            id="c-email"
            className="input"
            type="email"
            required
            placeholder="you@company.com"
            value={form.email}
            onChange={(e) => setForm({ ...form, email: e.target.value })}
          />
        </div>
      </div>
      <div className="field" style={{ marginTop: 15 }}>
        <label htmlFor="c-subject">Subject</label>
        <select
          id="c-subject"
          className="select"
          value={form.subject}
          onChange={(e) => setForm({ ...form, subject: e.target.value })}
        >
          <option>General enquiry</option>
          <option>Technical support</option>
          <option>Billing &amp; refunds</option>
          <option>Managed Valkey waitlist</option>
          <option>Partnership / Startup plan</option>
        </select>
      </div>
      <div className="field" style={{ marginTop: 15 }}>
        <label htmlFor="c-message">Message</label>
        <textarea
          id="c-message"
          className="textarea"
          required
          style={{ minHeight: 150, fontFamily: "inherit", fontSize: 14.5 }}
          placeholder="Tell us how we can help…"
          value={form.message}
          onChange={(e) => setForm({ ...form, message: e.target.value })}
        />
      </div>
      <button className="btn btn-primary btn-block" type="submit" disabled={busy} style={{ marginTop: 20 }}>
        {busy ? "Sending…" : "Send Message →"}
      </button>
    </form>
  );
}
