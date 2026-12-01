import { NextResponse } from "next/server";
import crypto from "crypto";
import { findUserByEmail, verifyPassword, publicUser } from "@/lib/authStore";
import { signSession, SESSION_COOKIE, SESSION_MAX_AGE } from "@/lib/session";

export const dynamic = "force-dynamic";

export async function POST(request) {
  let body = {};
  try {
    body = await request.json();
  } catch {
    return NextResponse.json({ error: "bad_request", message: "JSON body expected." }, { status: 400 });
  }

  const email = String(body.email || "").trim().toLowerCase();
  const password = String(body.password || "");

  const user = findUserByEmail(email);

  // Constant-ish timing: always run one scrypt even for unknown emails.
  const stored =
    user?.passwordHash ||
    `scrypt:${crypto.randomBytes(16).toString("hex")}:${crypto.randomBytes(64).toString("hex")}`;
  const ok = verifyPassword(password, stored) && !!user?.passwordHash;

  if (!user || !ok) {
    return NextResponse.json({ error: "unauthorized", message: "Invalid email or password." }, { status: 401 });
  }

  const res = NextResponse.json({ user: publicUser(user) });
  res.cookies.set(SESSION_COOKIE, signSession(user.id), {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: SESSION_MAX_AGE,
  });
  return res;
}
