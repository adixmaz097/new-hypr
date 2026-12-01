import { NextResponse } from "next/server";
import crypto from "crypto";

export const dynamic = "force-dynamic";

const COOKIE = "hv_gh_state";

export async function GET(request) {
  const clientId = process.env.GITHUB_CLIENT_ID;
  const secret = process.env.GITHUB_CLIENT_SECRET;
  const origin = request.nextUrl.origin;

  if (!clientId || !secret) {
    return NextResponse.redirect(`${origin}/login?error=github_not_configured`);
  }

  const state = crypto.randomBytes(16).toString("hex");
  const redirectUri = `${origin}/api/auth/github/callback`;
  const url =
    `https://github.com/login/oauth/authorize` +
    `?client_id=${encodeURIComponent(clientId)}` +
    `&redirect_uri=${encodeURIComponent(redirectUri)}` +
    `&scope=${encodeURIComponent("read:user user:email")}` +
    `&state=${state}`;

  const res = NextResponse.redirect(url);
  res.cookies.set(COOKIE, state, {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: 600,
  });
  return res;
}
