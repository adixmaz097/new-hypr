import { NextResponse } from "next/server";
import { requireSession } from "@/lib/authMiddleware";
import { createApiKey, listApiKeys, publicUser } from "@/lib/authStore";

export const dynamic = "force-dynamic";

/*
 * Legacy alias for POST /api/keys (kept so older docs/clients keep working).
 * Now requires a signed-in session — keys are never minted for arbitrary
 * emails anymore.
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

  const created = createApiKey(auth.user.id, body.name);
  if (!created) {
    return NextResponse.json({ error: "internal", message: "Could not create API key." }, { status: 500 });
  }

  return NextResponse.json(
    {
      user: publicUser(auth.user),
      keys: listApiKeys(auth.user.id),
      rawKey: created.rawKey,
    },
    { status: 201 }
  );
}
