const TOKEN_RE = /(?<!:)(\/\/[^\n]*|#[^\n]*)|("(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*'|`(?:[^`\\]|\\.)*`)|\b(import|from|as|def|class|return|const|let|var|await|async|function|for|in|if|elif|else|True|False|None|true|false|null|new|while|with|not|and|or|print)\b|(\b\d[\d._]*\b)|([A-Za-z_][\w.]*)(?=\s*\()/g;

function tokenizeLine(line, keyPrefix) {
  const out = [];
  let last = 0;
  let m;
  const re = new RegExp(TOKEN_RE.source, "g");
  let i = 0;
  while ((m = re.exec(line)) !== null) {
    if (m[0].length === 0) {
      re.lastIndex++;
      continue;
    }
    if (m.index > last) out.push(line.slice(last, m.index));
    const cls = m[1] ? "tok-com" : m[2] ? "tok-str" : m[3] ? "tok-kw" : m[4] ? "tok-num" : "tok-fn";
    out.push(
      <span className={cls} key={`${keyPrefix}-${i++}`}>
        {m[0]}
      </span>
    );
    last = m.index + m[0].length;
  }
  if (last < line.length) out.push(line.slice(last));
  return out;
}

export default function CodeHighlight({ code }) {
  const lines = String(code ?? "").split("\n");
  return lines.map((line, li) => (
    <span key={li}>
      {tokenizeLine(line, li)}
      {li < lines.length - 1 ? "\n" : ""}
    </span>
  ));
}
