import { NextResponse } from "next/server";
import {
  validateEmail,
  isDisposableEmail,
  findUserByEmail,
  createUser,
  hashPassword,
  publicUser,
} from "@/lib/authStore";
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
  const name = String(body.name || "").trim();

  if (!validateEmail(email)) {
    return NextResponse.json({ error: "bad_request", message: "A valid email address is required." }, { status: 400 });
  }
  if (isDisposableEmail(email)) {
    return NextResponse.json(
      { error: "forbidden", message: "Disposable email domains are not allowed. Use a permanent address." },
      { status: 403 }
    );
  }
  if (password.length < 8) {
    return NextResponse.json({ error: "bad_request", message: "Password must be at least 8 characters." }, { status: 400 });
  }
  if (findUserByEmail(email)) {
    return NextResponse.json({ error: "conflict", message: "An account with this email already exists. Sign in instead." }, { status: 409 });
  }

  const user = createUser({ email, name, passwordHash: hashPassword(password) });

  const res = NextResponse.json({ user: publicUser(user) }, { status: 201 });
  res.cookies.set(SESSION_COOKIE, signSession(user.id), {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: SESSION_MAX_AGE,
  });
  return res;
}
