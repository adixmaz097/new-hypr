import "../legal.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";

export const metadata = {
  title: "Privacy Policy",
  description: "How HyprVector Cloud collects, uses and protects your data.",
};

export default function PrivacyPage() {
  return (
    <>
      <Navbar />
      <section className="legal-hero">
        <div className="container">
          <span className="badge badge-live legal-badge">Legal</span>
          <h1 className="legal-title">
            Privacy <span className="grad-text">Policy</span>
          </h1>
          <p className="legal-updated">Last updated: December 1, 2026</p>
        </div>
      </section>

      <div className="container legal-body">
        <h2 className="legal-h2">1. Overview</h2>
        <p className="legal-p">
          This Privacy Policy explains how HyprVector Cloud (&quot;HyprVector&quot;, &quot;we&quot;,
          &quot;us&quot;) collects, uses, stores and protects information when you use our website,
          dashboard and API services (collectively, the &quot;Service&quot;). By using the Service you
          agree to the collection and use of information as described here.
        </p>

        <h2 className="legal-h2">2. Information We Collect</h2>
        <ul>
        <li className="legal-li">
          <span><strong>Account information:</strong> your email address, plan selection and API key metadata (key identifier, creation date, usage counters).</span>
        </li>
        <li className="legal-li">
          <span><strong>Usage data:</strong> request counts, vector and query usage, collection counts and latency metrics — used for billing, rate limiting and service health.</span>
        </li>
        <li className="legal-li">
          <span><strong>Content you submit:</strong> the text, vectors and metadata you upsert through the API. This content is processed to provide the Service (including generating built-in embeddings) and is never sold.</span>
        </li>
        <li className="legal-li">
          <span><strong>Cookies:</strong> a single session cookie (<code>hv_session</code>) keeps you signed in to the dashboard. We use no advertising or third-party tracking cookies.</span>
        </li>
        </ul>

        <h2 className="legal-h2">3. How We Use Information</h2>
        <p className="legal-p">We use the information we collect to:</p>
        <ul>
        <li className="legal-li"><span>Provide, operate and maintain the Service (vector storage, embedding generation, search).</span></li>
        <li className="legal-li"><span>Enforce plan limits, rate limits and per-account namespace isolation.</span></li>
        <li className="legal-li"><span>Process payments and send transactional messages (receipts, quota alerts, incident notices).</span></li>
        <li className="legal-li"><span>Improve reliability, performance and security of the Service.</span></li>
        <li className="legal-li"><span>Respond to support requests you send to us.</span></li>
        </ul>

        <h2 className="legal-h2">4. Data Sharing</h2>
        <p className="legal-p">
          We do not sell, rent or trade your personal information. We share data only with:
          (a) payment processors to bill for paid plans; (b) infrastructure providers who host the
          Service under contractual confidentiality obligations; and (c) authorities when required by
          applicable law.
        </p>

        <h2 className="legal-h2">5. Data Security</h2>
        <p className="legal-p">
          All traffic is encrypted in transit (TLS). API keys are transmitted as Bearer tokens and
          are checked in constant time. Each account&apos;s data is isolated in its own namespace so
          one customer can never read another customer&apos;s collections. Payload size is capped at
          2MB per request. Access to production systems is restricted to authorised engineering
          personnel.
        </p>

        <h2 className="legal-h2">6. Data Retention</h2>
        <p className="legal-p">
          We retain account information for as long as your account is active. When you delete a
          collection or revoke an API key, the associated data is removed from active storage
          promptly and from backups within 30 days. You can request full account deletion at any
          time by emailing <a href="mailto:support@hyprvector.com">support@hyprvector.com</a>.
        </p>

        <h2 className="legal-h2">7. Your Rights</h2>
        <p className="legal-p">
          Depending on your jurisdiction, you may have the right to access, correct, export or
          delete your personal data, and to object to or restrict certain processing. To exercise
          any of these rights, contact us at <a href="mailto:support@hyprvector.com">support@hyprvector.com</a>. We
          respond within 30 days.
        </p>

        <h2 className="legal-h2">8. Children&apos;s Privacy</h2>
        <p className="legal-p">
          The Service is not directed to children under 16. We do not knowingly collect personal
          information from children. If you believe a child has provided us information, contact us
          and we will delete it.
        </p>

        <h2 className="legal-h2">9. Changes to This Policy</h2>
        <p className="legal-p">
          We may update this Privacy Policy from time to time. Material changes will be announced on
          this page with an updated date. Continued use of the Service after changes constitutes
          acceptance of the revised policy.
        </p>

        <h2 className="legal-h2">10. Contact</h2>
        <div className="legal-box">
          Questions about this Privacy Policy? Email{" "}
          <a href="mailto:support@hyprvector.com">support@hyprvector.com</a> or use our{" "}
          <a href="/contact">contact form</a>. HyprVector Cloud, Ghaziabad, Uttar Pradesh, India.
        </div>
      </div>
      <Footer />
    </>
  );
}
