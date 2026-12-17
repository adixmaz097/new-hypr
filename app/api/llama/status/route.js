import { discoverLlama, normalizeBaseUrl } from "@/lib/llama";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

export async function GET(request) {
  const requestedUrl = new URL(request.url).searchParams.get("url");
  let preferredUrl;

  if (requestedUrl) {
    try {
      preferredUrl = normalizeBaseUrl(requestedUrl);
    } catch (error) {
      return Response.json({ connected: false, models: [], message: error.message }, { status: 400 });
    }
  }

  const status = await discoverLlama(preferredUrl);
  return Response.json(status, {
    headers: { "Cache-Control": "no-store, max-age=0" },
  });
}
