import { NextResponse } from "next/server";
import { requireSession } from "@/lib/authMiddleware";
import { revokeApiKeyById, revokeAllApiKeys, listApiKeys, publicUser } from "@/lib/authStore";

export const dynamic = "force-dynamic";

/*
 * Legacy alias for DELETE /api/keys/[id].
 * POST { id? } — revokes that key, or every active key when no id is given.
 */
export async function POST(request) {
  const auth = await requireSession(request);
  if (auth.error) return auth.error;

  let body = {};
  try {
    body = await request.json();
  } catch {
    /* empty body is fine */
  }

  if (body.id) {
    const done = revokeApiKeyById(body.id, auth.user.id);
    if (!done) {
      return NextResponse.json({ error: "not_found", message: "API key not found." }, { status: 404 });
    }
  } else {
    revokeAllApiKeys(auth.user.id);
  }

  return NextResponse.json({
    ok: true,
    message: "API key revoked. Generate a new key to keep using the API.",
    user: publicUser(auth.user),
    keys: listApiKeys(auth.user.id),
  });
}
