import "../legal.css";
import Navbar from "@/components/Navbar";
import Footer from "@/components/Footer";
import ContactForm from "@/components/ContactForm";

export const metadata = {
  title: "Contact & Support",
  description: "Get in touch with the HyprVector Cloud team — support, billing and sales.",
};

export default function ContactPage() {
  return (
    <>
      <Navbar />
      <section className="legal-hero">
        <div className="container">
          <span className="badge badge-live legal-badge">Support</span>
          <h1 className="legal-title">
            Contact &amp; <span className="grad-text">Support</span>
          </h1>
          <p className="legal-updated">We reply within 1 business day.</p>
        </div>
      </section>

      <div className="container legal-body" style={{ maxWidth: "var(--container)" }}>
        <div className="contact-grid">
          <ContactForm />

          <div>
            <div className="contact-card">
              <h3 style={{ fontSize: 17, fontWeight: 750 }}>Reach us directly</h3>

              <div className="contact-info-item">
                <div className="contact-info-icon">
                  <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8">
                    <rect x="2" y="4" width="20" height="16" rx="2" />
                    <path d="m2 7 10 7 10-7" />
                  </svg>
                </div>
                <div>
                  <h4>Support</h4>
                  <p>
                    <a href="mailto:support@hyprvector.com" style={{ color: "var(--accent)" }}>support@hyprvector.com</a>
                    <br />
                    Technical issues, API questions, incidents.
                  </p>
                </div>
              </div>

              <div className="contact-info-item">
                <div className="contact-info-icon">
                  <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8">
                    <rect x="2" y="5" width="20" height="14" rx="2" />
                    <path d="M2 10h20" />
                  </svg>
                </div>
                <div>
                  <h4>Billing &amp; Refunds</h4>
                  <p>
                    <a href="mailto:billing@hyprvector.com" style={{ color: "var(--accent)" }}>billing@hyprvector.com</a>
                    <br />
                    Invoices, plan changes, refund requests.
                  </p>
                </div>
              </div>

              <div className="contact-info-item">
                <div className="contact-info-icon">
                  <svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.8">
                    <path d="M12 2l8 4v6c0 5-3.4 9.4-8 10-4.6-.6-8-5-8-10V6l8-4z" />
                  </svg>
                </div>
                <div>
                  <h4>Legal</h4>
                  <p>
                    <a href="mailto:legal@hyprvector.com" style={{ color: "var(--accent)" }}>legal@hyprvector.com</a>
                    <br />
                    Privacy, terms and compliance enquiries.
                  </p>
                </div>
              </div>
            </div>

            <div className="contact-card">
              <h3 style={{ fontSize: 17, fontWeight: 750 }}>Company</h3>
              <p className="legal-p" style={{ marginTop: 10 }}>
                <strong>HyprVector Cloud</strong>
                <br />
                Ghaziabad, Uttar Pradesh, India
              </p>
              <p className="legal-p">
                The Backend Built for AI Agents &amp; Apps. Before writing in, you may find your
                answer in the <a href="/docs">docs</a> — quickstart, auth, search and filters are
                all covered there.
              </p>
            </div>
          </div>
        </div>
      </div>
      <Footer />
    </>
  );
}
