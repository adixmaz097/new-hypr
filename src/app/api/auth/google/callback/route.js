import { NextResponse } from "next/server";
import { findOrCreateOAuthUser } from "@/lib/authStore";
import { signSession, SESSION_COOKIE, SESSION_MAX_AGE } from "@/lib/session";

export const dynamic = "force-dynamic";

const STATE_COOKIE = "hv_gg_state";

export async function GET(request) {
  const appUrl = (process.env.NEXT_PUBLIC_APP_URL || request.nextUrl.origin).replace(/\/+$/, "");
  const code = request.nextUrl.searchParams.get("code");
  const state = request.nextUrl.searchParams.get("state");
  const savedState = request.cookies.get(STATE_COOKIE)?.value;

  const fail = (reason) => NextResponse.redirect(`${appUrl}/login?error=${reason}`);

  if (!code || !state || !savedState || state !== savedState) {
    return fail("google_state");
  }

  const clientId = process.env.GOOGLE_CLIENT_ID;
  const secret = process.env.GOOGLE_CLIENT_SECRET;
  if (!clientId || !secret) {
    return fail("google_not_configured");
  }

  const redirectUri = `${appUrl}/api/auth/google/callback`;

  // Exchange the code for an access token.
  let accessToken;
  try {
    const tokenRes = await fetch("https://oauth2.googleapis.com/token", {
      method: "POST",
      headers: { "content-type": "application/x-www-form-urlencoded" },
      body: new URLSearchParams({
        client_id: clientId,
        client_secret: secret,
        code,
        redirect_uri: redirectUri,
        grant_type: "authorization_code",
      }),
      cache: "no-store",
    });
    const tokenData = await tokenRes.json();
    accessToken = tokenData.access_token;
  } catch {
    return fail("google_exchange");
  }
  if (!accessToken) return fail("google_exchange");

  // Fetch the Google profile.
  let profile;
  try {
    const profileRes = await fetch("https://www.googleapis.com/oauth2/v2/userinfo", {
      headers: { authorization: `Bearer ${accessToken}` },
      cache: "no-store",
    });
    profile = await profileRes.json();
  } catch {
    return fail("google_profile");
  }
  if (!profile || !profile.id) return fail("google_profile");

  // Only verified Google emails may sign in / link.
  if (profile.verified_email !== true) {
    return fail("google_unverified");
  }
  const email = (profile.email || "").toLowerCase();
  if (!email) return fail("google_profile");

  const user = findOrCreateOAuthUser({
    email,
    name: profile.name || email.split("@")[0],
    googleId: String(profile.id),
  });

  const res = NextResponse.redirect(`${appUrl}/dashboard`);
  res.cookies.set(SESSION_COOKIE, signSession(user.id), {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: SESSION_MAX_AGE,
  });
  res.cookies.set(STATE_COOKIE, "", { httpOnly: true, path: "/", maxAge: 0 });
  return res;
}
