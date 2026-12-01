import { NextResponse } from "next/server";
import { findUserByUserId, revokeApiKey, publicUser } from "@/lib/keys-store";

export const dynamic = "force-dynamic";

export async function POST(request) {
  const userId = request.cookies.get("hv_session")?.value;
  const user = userId ? findUserByUserId(userId) : null;

  if (!user) {
    return NextResponse.json(
      { error: "unauthorized", message: "No active session." },
      { status: 401 }
    );
  }

  const updated = revokeApiKey(user.userId);
  const res = NextResponse.json({
    ok: true,
    message: "API key revoked. Generate a new key to keep using the API.",
    user: publicUser(updated),
  });
  res.cookies.set("hv_session", "", { httpOnly: true, path: "/", maxAge: 0 });
  return res;
}
