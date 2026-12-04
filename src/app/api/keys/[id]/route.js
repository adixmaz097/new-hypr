import { NextResponse } from "next/server";
import { requireSession } from "@/lib/authMiddleware";
import { revokeApiKeyById, listApiKeys } from "@/lib/authStore";

export const dynamic = "force-dynamic";

/* DELETE /api/keys/[id] — revoke one of the signed-in user's own keys. */
export async function DELETE(request, context) {
  const auth = await requireSession(request);
  if (auth.error) return auth.error;

  const id = context?.params?.id;
  const done = revokeApiKeyById(id, auth.user.id);
  if (!done) {
    return NextResponse.json({ error: "not_found", message: "API key not found." }, { status: 404 });
  }
  return NextResponse.json({ ok: true, keys: listApiKeys(auth.user.id) });
}
