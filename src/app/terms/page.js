import "../legal.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";

export const metadata = {
  title: "Terms of Service",
  description: "The terms and conditions governing your use of HyprVector Cloud.",
};

export default function TermsPage() {
  return (
    <>
      <Navbar />
      <section className="legal-hero">
        <div className="container">
          <span className="badge badge-live legal-badge">Legal</span>
          <h1 className="legal-title">
            Terms of <span className="grad-text">Service</span>
          </h1>
          <p className="legal-updated">Last updated: December 1, 2026</p>
        </div>
      </section>

      <div className="container legal-body">
        <h2 className="legal-h2">1. Agreement</h2>
        <p className="legal-p">
          These Terms of Service (&quot;Terms&quot;) govern your access to and use of the HyprVector
          Cloud website, dashboard, APIs and related services (the &quot;Service&quot;) provided by
          HyprVector Cloud (&quot;HyprVector&quot;, &quot;we&quot;, &quot;us&quot;). By creating an
          account or using the Service you agree to be bound by these Terms. If you are using the
          Service on behalf of an organisation, you represent that you have authority to bind that
          organisation.
        </p>

        <h2 className="legal-h2">2. The Service</h2>
        <p className="legal-p">HyprVector currently offers two products:</p>
        <ul>
          <li className="legal-li">
            <span><strong>HyprVector</strong> (live) — a managed cloud vector database with built-in Artificial Intelligence (AI) embeddings, accessed through collections, one API link and one API key.</span>
          </li>
          <li className="legal-li">
            <span><strong>Managed Valkey</strong> (coming soon) — an ultra-fast in-memory key-value cache and agent session store with a Redis-compatible API. Access is offered via waitlist and early access at our discretion.</span>
          </li>
        </ul>
        <p className="legal-p">
          We may modify, add or remove features with reasonable notice where practicable. Free-plan
          quotas (25,000 vectors, 5,000 queries/day, 1 collection) and paid-plan quotas are
          published on our pricing page and enforced automatically.
        </p>

        <h2 className="legal-h2">3. Accounts &amp; API Keys</h2>
        <ul>
          <li className="legal-li"><span>You must provide a valid email address and keep your account information accurate.</span></li>
          <li className="legal-li"><span>API keys (format <code>hv-sk-…</code>) are personal to your account. You are responsible for all activity performed with your keys.</span></li>
          <li className="legal-li"><span>Keep keys secret. If a key is compromised, revoke it immediately from the dashboard and generate a new one.</span></li>
          <li className="legal-li"><span>Each account operates in an isolated namespace; attempting to access another account&apos;s data is prohibited.</span></li>
        </ul>

        <h2 className="legal-h2">4. Acceptable Use</h2>
        <p className="legal-p">You agree not to use the Service to:</p>
        <ul>
          <li className="legal-li"><span>Violate any applicable law, regulation or third-party right.</span></li>
          <li className="legal-li"><span>Store or distribute malware, illegal content, or content that infringes intellectual property rights.</span></li>
          <li className="legal-li"><span>Attempt to bypass rate limits (60 requests/minute per key), payload caps (2MB) or usage quotas.</span></li>
          <li className="legal-li"><span>Probe, scan or test the vulnerability of the Service, or interfere with its operation, except through coordinated disclosure to us.</span></li>
          <li className="legal-li"><span>Resell or sublicense the Service without our prior written consent.</span></li>
        </ul>

        <h2 className="legal-h2">5. Payments, Billing &amp; Renewal</h2>
        <p className="legal-p">
          Paid plans (Standard and Startup) are billed in advance on a monthly basis in INR or USD
          as selected at checkout, and renew automatically until cancelled. Prices are shown on the
          pricing page and may change with at least 30 days&apos; notice before your next renewal.
          Taxes may be added where required by law. Failure to pay may result in suspension of the
          Service.
        </p>

        <h2 className="legal-h2">6. Cancellation &amp; Refunds</h2>
        <p className="legal-p">
          You may cancel a paid subscription at any time from the dashboard or by emailing{" "}
          <a href="mailto:support@hyprvector.com">support@hyprvector.com</a>; cancellation takes
          effect at the end of the current billing period. Refund eligibility is described in our{" "}
          <a href="/refund">Refund &amp; Cancellation Policy</a>, which forms part of these Terms.
        </p>

        <h2 className="legal-h2">7. Your Content</h2>
        <p className="legal-p">
          You retain all rights to the text, vectors and metadata you submit to the Service
          (&quot;Your Content&quot;). You grant us a limited licence to host, process and transmit
          Your Content solely to provide the Service (including generating built-in embeddings and
          executing your queries). You are responsible for the lawfulness of Your Content.
        </p>

        <h2 className="legal-h2">8. Intellectual Property</h2>
        <p className="legal-p">
          The Service, including its software, design, trademarks and documentation, is owned by
          HyprVector and protected by intellectual property laws. We grant you a limited,
          non-exclusive, non-transferable right to access and use the Service in accordance with
          these Terms.
        </p>

        <h2 className="legal-h2">9. Service Availability</h2>
        <p className="legal-p">
          We work hard to keep the Service fast and reliable, but it is provided on an
          &quot;as available&quot; basis. We do not guarantee uninterrupted or error-free operation.
          Scheduled maintenance will be announced where practicable.
        </p>

        <h2 className="legal-h2">10. Disclaimer &amp; Limitation of Liability</h2>
        <p className="legal-p">
          To the maximum extent permitted by law, the Service is provided &quot;as is&quot; without
          warranties of any kind, and HyprVector shall not be liable for any indirect, incidental,
          special, consequential or punitive damages, or any loss of data, profits or business
          interruption. Our total aggregate liability arising out of these Terms shall not exceed
          the amounts you paid to us in the twelve (12) months preceding the claim, or USD 100 if
          you are on the Free plan.
        </p>

        <h2 className="legal-h2">11. Termination</h2>
        <p className="legal-p">
          We may suspend or terminate access to the Service if you materially breach these Terms
          (including non-payment or abusive use), with notice where practicable. You may stop using
          the Service at any time. Sections that by their nature should survive termination
          (including licences granted, disclaimers and liability limits) will survive.
        </p>

        <h2 className="legal-h2">12. Changes to These Terms</h2>
        <p className="legal-p">
          We may update these Terms from time to time. Material changes will be posted on this page
          with an updated date. Continued use after changes take effect constitutes acceptance.
        </p>

        <h2 className="legal-h2">13. Governing Law &amp; Contact</h2>
        <div className="legal-box">
          These Terms are governed by the laws of India, with courts located in Ghaziabad, Uttar
          Pradesh having exclusive jurisdiction. Questions? Email{" "}
          <a href="mailto:legal@hyprvector.com">legal@hyprvector.com</a> or use our{" "}
          <a href="/contact">contact form</a>.
        </div>
      </div>
      <Footer />
    </>
  );
}
