import { NextResponse } from "next/server";
import { requireSession } from "@/lib/authMiddleware";
import { publicUser, listApiKeys } from "@/lib/authStore";

export const dynamic = "force-dynamic";

/* Legacy alias — current user + key list (metadata only). */
export async function GET(request) {
  const auth = await requireSession(request);
  if (auth.error) return auth.error;
  return NextResponse.json({ user: publicUser(auth.user), keys: listApiKeys(auth.user.id) });
}
