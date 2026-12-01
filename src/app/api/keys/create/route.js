import { NextResponse } from "next/server";
import { upsertUser, publicUser } from "@/lib/keys-store";

export const dynamic = "force-dynamic";

const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;

export async function POST(request) {
  let body = {};
  try {
    body = await request.json();
  } catch {
    return NextResponse.json(
      { error: "bad_request", message: "JSON body expected." },
      { status: 400 }
    );
  }

  const email = String(body.email || "").trim().toLowerCase();
  if (!email || !EMAIL_RE.test(email)) {
    return NextResponse.json(
      { error: "bad_request", message: "A valid email address is required." },
      { status: 400 }
    );
  }

  const user = upsertUser(email);

  const res = NextResponse.json({ user: publicUser(user) }, { status: 201 });
  res.cookies.set("hv_session", user.userId, {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: 60 * 60 * 24 * 30,
  });
  return res;
}
