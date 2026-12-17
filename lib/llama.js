const FALLBACK_PORTS = [8080, 8081, 8000, 1234, 5000];
const REQUEST_TIMEOUT_MS = 1_100;

export function normalizeBaseUrl(value) {
  if (typeof value !== "string" || !value.trim()) {
    throw new Error("Enter a llama.cpp server address.");
  }

  let parsed;
  try {
    parsed = new URL(value.trim());
  } catch {
    throw new Error("Use a full address, for example http://127.0.0.1:8080.");
  }

  if (!["http:", "https:"].includes(parsed.protocol)) {
    throw new Error("The server address must start with http:// or https://.");
  }
  if (parsed.username || parsed.password) {
    throw new Error("Server addresses with embedded credentials are not supported.");
  }

  return parsed.toString().replace(/\/+$/, "");
}

function candidateUrls(preferredUrl) {
  const values = [];
  const add = (value) => {
    if (!value) return;
    try {
      const normalized = normalizeBaseUrl(value);
      if (!values.includes(normalized)) values.push(normalized);
    } catch {
      // Ignore malformed environment values and keep checking known endpoints.
    }
  };

  add(preferredUrl);
  for (const value of (process.env.LLAMA_SERVER_URLS || "").split(",")) add(value);
  add(process.env.LLAMA_SERVER_URL);
  for (const port of FALLBACK_PORTS) add(`http://127.0.0.1:${port}`);
  return values;
}

async function requestModels(baseUrl) {
  try {
    const response = await fetch(`${baseUrl}/v1/models`, {
      method: "GET",
      headers: { Accept: "application/json" },
      cache: "no-store",
      redirect: "manual",
      signal: AbortSignal.timeout(REQUEST_TIMEOUT_MS),
    });
    if (!response.ok) return null;

    const json = await response.json();
    const entries = Array.isArray(json?.data)
      ? json.data
      : Array.isArray(json?.models)
        ? json.models
        : [];
    const models = entries
      .map((entry) => {
        if (typeof entry === "string") return { id: entry, name: entry };
        const id = entry?.id || entry?.model || entry?.name;
        return id ? { id: String(id), name: String(entry?.name || id) } : null;
      })
      .filter(Boolean);

    // A healthy OpenAI-compatible endpoint can occasionally omit the model list.
    // Keep it selectable in that case; llama.cpp still accepts the `model` field.
    if (models.length === 0) {
      models.push({ id: "local-model", name: "Local model" });
    }

    return { baseUrl, models };
  } catch {
    return null;
  }
}

export async function discoverLlama(preferredUrl) {
  const candidates = candidateUrls(preferredUrl);
  const [priority, ...rest] = candidates;

  if (priority) {
    const preferred = await requestModels(priority);
    if (preferred) {
      return { connected: true, ...preferred, checkedAt: new Date().toISOString() };
    }
  }

  const found = await Promise.all(rest.map((url) => requestModels(url)));
  const connection = found.find(Boolean);
  if (connection) {
    return { connected: true, ...connection, checkedAt: new Date().toISOString() };
  }

  return {
    connected: false,
    baseUrl: null,
    models: [],
    checkedAt: new Date().toISOString(),
    message: "No llama.cpp server found. Start llama-server on port 8080 or set a server URL in Settings.",
  };
}

export function isSafeChatPayload(payload) {
  if (!payload || typeof payload !== "object") return false;
  if (typeof payload.model !== "string" || !payload.model.trim()) return false;
  if (!Array.isArray(payload.messages) || payload.messages.length === 0) return false;
  if (payload.messages.length > 200) return false;
  return payload.messages.every(
    (message) =>
      message &&
      ["system", "user", "assistant"].includes(message.role) &&
      typeof message.content === "string" &&
      message.content.length <= 100_000,
  );
}
