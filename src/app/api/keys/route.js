import { NextResponse } from "next/server";
import { requireSession } from "@/lib/authMiddleware";
import { createApiKey, listApiKeys } from "@/lib/authStore";

export const dynamic = "force-dynamic";

/* GET /api/keys — list the signed-in user's API keys (metadata only). */
export async function GET(request) {
  const auth = await requireSession(request);
  if (auth.error) return auth.error;
  return NextResponse.json({ keys: listApiKeys(auth.user.id) });
}

/* POST /api/keys — create a key. The raw key is returned ONCE here. */
export async function POST(request) {
  const auth = await requireSession(request);
  if (auth.error) return auth.error;

  let body = {};
  try {
    body = await request.json();
  } catch {
    /* empty body is fine */
  }
  const name = String(body.name || "").trim();

  const created = createApiKey(auth.user.id, name);
  if (!created) {
    return NextResponse.json({ error: "internal", message: "Could not create API key." }, { status: 500 });
  }

  return NextResponse.json(
    { key: { ...created.record, keyHash: undefined }, rawKey: created.rawKey },
    { status: 201 }
  );
}
