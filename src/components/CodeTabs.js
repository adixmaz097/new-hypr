"use client";

import { useState } from "react";
import CopyButton from "./CopyButton";
import CodeHighlight from "./CodeHighlight";

const LANG_LABELS = {
  python: "Python",
  javascript: "JavaScript",
  curl: "cURL",
};

export default function CodeTabs({ tabs, title }) {
  const keys = Object.keys(tabs);
  const [active, setActive] = useState(keys[0]);

  return (
    <div className="code-block">
      <div className="code-head">
        <div className="code-tabs">
          {keys.map((k) => (
            <button
              key={k}
              type="button"
              className={`code-tab ${active === k ? "active" : ""}`}
              onClick={() => setActive(k)}
            >
              {LANG_LABELS[k] || k}
            </button>
          ))}
        </div>
        <div style={{ display: "flex", alignItems: "center", gap: 10 }}>
          {title ? <span className="code-lang">{title}</span> : null}
          <CopyButton text={tabs[active]} />
        </div>
      </div>
      <pre>
        <code>
          <CodeHighlight code={tabs[active]} />
        </code>
      </pre>
    </div>
  );
}
