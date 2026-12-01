import { NextResponse } from "next/server";
import { findUserByUserId, publicUser } from "@/lib/keys-store";

export const dynamic = "force-dynamic";

export async function GET(request) {
  const userId = request.cookies.get("hv_session")?.value;
  const user = userId ? findUserByUserId(userId) : null;

  if (!user || user.revoked) {
    return NextResponse.json(
      { error: "unauthorized", message: "No active session. Create an API key to sign in." },
      { status: 401 }
    );
  }

  return NextResponse.json({ user: publicUser(user) });
}
