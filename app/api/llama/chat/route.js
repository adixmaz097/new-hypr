import { discoverLlama, isSafeChatPayload, normalizeBaseUrl } from "@/lib/llama";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";
export const maxDuration = 600;

export async function POST(request) {
  let payload;
  try {
    payload = await request.json();
  } catch {
    return Response.json({ error: "The chat request could not be read." }, { status: 400 });
  }

  if (!isSafeChatPayload(payload)) {
    return Response.json({ error: "Choose a model and send a valid message to begin." }, { status: 400 });
  }

  let baseUrl;
  try {
    baseUrl = payload.baseUrl ? normalizeBaseUrl(payload.baseUrl) : null;
  } catch (error) {
    return Response.json({ error: error.message }, { status: 400 });
  }

  if (!baseUrl) {
    const connection = await discoverLlama();
    if (!connection.connected) {
      return Response.json({ error: connection.message }, { status: 503 });
    }
    baseUrl = connection.baseUrl;
  }

  let upstream;
  try {
    upstream = await fetch(`${baseUrl}/v1/chat/completions`, {
      method: "POST",
      headers: { "Content-Type": "application/json", Accept: "text/event-stream" },
      body: JSON.stringify({
        model: payload.model,
        messages: payload.messages,
        stream: true,
        temperature: typeof payload.temperature === "number" ? payload.temperature : 0.7,
      }),
      cache: "no-store",
      redirect: "manual",
      signal: AbortSignal.timeout(600_000),
    });
  } catch (error) {
    const isTimeout = error?.name === "TimeoutError";
    return Response.json(
      { error: isTimeout ? "The local model took too long to respond." : "Could not reach llama.cpp. Check that the server is still running." },
      { status: 502 },
    );
  }

  if (!upstream.ok) {
    let detail = "The local model returned an error.";
    try {
      const body = await upstream.json();
      detail = body?.error?.message || body?.error || body?.message || detail;
      if (typeof detail !== "string") detail = JSON.stringify(detail);
    } catch {
      // The response body may be plain text or empty.
    }
    return Response.json({ error: String(detail).slice(0, 700) }, { status: 502 });
  }

  if (!upstream.body) {
    return Response.json({ error: "llama.cpp returned an empty response." }, { status: 502 });
  }

  return new Response(upstream.body, {
    status: 200,
    headers: {
      "Content-Type": upstream.headers.get("content-type") || "text/event-stream; charset=utf-8",
      "Cache-Control": "no-cache, no-transform",
      "X-Accel-Buffering": "no",
    },
  });
}
