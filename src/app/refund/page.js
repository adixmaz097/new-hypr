import "../legal.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";

export const metadata = {
  title: "Refund & Cancellation Policy",
  description: "Refund and cancellation terms for HyprVector Cloud paid plans.",
};

export default function RefundPage() {
  return (
    <>
      <Navbar />
      <section className="legal-hero">
        <div className="container">
          <span className="badge badge-live legal-badge">Legal</span>
          <h1 className="legal-title">
            Refund &amp; <span className="grad-text">Cancellation Policy</span>
          </h1>
          <p className="legal-updated">Last updated: December 1, 2026</p>
        </div>
      </section>

      <div className="container legal-body">
        <h2 className="legal-h2">1. Overview</h2>
        <p className="legal-p">
          We want you to build with confidence. This policy explains how cancellations and refunds
          work for HyprVector Cloud paid plans (Standard and Startup). The Free plan is free
          forever and requires no payment method.
        </p>

        <h2 className="legal-h2">2. Cancellation</h2>
        <ul>
          <li className="legal-li">
            <span>You can cancel your subscription at any time from the dashboard, or by emailing{" "}
            <a href="mailto:billing@hyprvector.com">billing@hyprvector.com</a> from your account
            email.</span>
          </li>
          <li className="legal-li">
            <span>Cancellation takes effect at the end of your current billing period. You keep full
            access to paid features until then, and your account automatically moves to the Free
            plan afterwards.</span>
          </li>
          <li className="legal-li">
            <span>If your usage exceeds Free-plan limits after downgrade, further upserts may be
            rejected with <code>402 vector_limit_exceeded</code> until you upgrade again or delete
            data.</span>
          </li>
        </ul>

        <h2 className="legal-h2">3. Refund Eligibility</h2>
        <ul>
          <li className="legal-li">
            <span><strong>7-day money-back guarantee:</strong> if you are a first-time subscriber and
            request a refund within 7 days of your first payment, we will refund the full amount of
            that payment — no questions asked.</span>
          </li>
          <li className="legal-li">
            <span><strong>Service issues:</strong> if a confirmed outage or defect on our side made
            the Service substantially unavailable during your billing period, contact us within 14
            days and we will issue a pro-rata refund or equivalent service credit.</span>
          </li>
          <li className="legal-li">
            <span><strong>Renewals:</strong> automatic renewal charges are refundable if requested
            within 5 days of the renewal date, provided usage during that period stayed within
            Free-plan limits.</span>
          </li>
          <li className="legal-li">
            <span><strong>Non-refundable:</strong> refunds are not available for partial billing
            periods after the 7-day window, for accounts terminated for violations of our{" "}
            <a href="/terms">Terms of Service</a>, or for charges older than 60 days.</span>
          </li>
        </ul>

        <h2 className="legal-h2">4. How to Request a Refund</h2>
        <p className="legal-p">
          Email <a href="mailto:billing@hyprvector.com">billing@hyprvector.com</a> from your
          registered email address with your invoice number (or use the{" "}
          <a href="/contact">contact form</a>). We acknowledge every request within 1 business day
          and resolve eligible refunds within 5–10 business days. Approved refunds are credited to
          the original payment method (UPI, card, or net-banking via our payment processor).
        </p>

        <h2 className="legal-h2">5. Plan Changes</h2>
        <p className="legal-p">
          Upgrades take effect immediately and are prorated. Downgrades take effect at the next
          renewal. If you upgrade and request a refund under the 7-day guarantee, the refund covers
          the original first payment of the subscription.
        </p>

        <h2 className="legal-h2">6. Payment Failures</h2>
        <p className="legal-p">
          If a renewal payment fails, we will retry and notify you by email. After repeated
          failures the account is moved to the Free plan; your data remains available within
          Free-plan limits.
        </p>

        <h2 className="legal-h2">7. Contact</h2>
        <div className="legal-box">
          Billing questions? Email{" "}
          <a href="mailto:billing@hyprvector.com">billing@hyprvector.com</a> — we respond within 1
          business day. HyprVector Cloud, Ghaziabad, Uttar Pradesh, India.
        </div>
      </div>
      <Footer />
    </>
  );
}
