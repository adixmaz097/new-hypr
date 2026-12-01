import { NextResponse } from "next/server";
import {
  findUserByGithubId,
  findUserByEmail,
  createUser,
  attachGithubId,
} from "@/lib/authStore";
import { signSession, SESSION_COOKIE, SESSION_MAX_AGE } from "@/lib/session";

export const dynamic = "force-dynamic";

const STATE_COOKIE = "hv_gh_state";
const MIN_ACCOUNT_AGE_MS = 30 * 24 * 60 * 60 * 1000; // 30 days

export async function GET(request) {
  const origin = request.nextUrl.origin;
  const code = request.nextUrl.searchParams.get("code");
  const state = request.nextUrl.searchParams.get("state");
  const savedState = request.cookies.get(STATE_COOKIE)?.value;

  const fail = (reason) => NextResponse.redirect(`${origin}/login?error=${reason}`);

  if (!code || !state || !savedState || state !== savedState) {
    return fail("github_state");
  }

  const clientId = process.env.GITHUB_CLIENT_ID;
  const secret = process.env.GITHUB_CLIENT_SECRET;
  if (!clientId || !secret) {
    return fail("github_not_configured");
  }

  // Exchange code for an access token.
  let token;
  try {
    const tokenRes = await fetch("https://github.com/login/oauth/access_token", {
      method: "POST",
      headers: { accept: "application/json", "content-type": "application/json" },
      body: JSON.stringify({
        client_id: clientId,
        client_secret: secret,
        code,
        redirect_uri: `${origin}/api/auth/github/callback`,
      }),
      cache: "no-store",
    });
    const tokenData = await tokenRes.json();
    token = tokenData.access_token;
  } catch {
    return fail("github_exchange");
  }
  if (!token) return fail("github_exchange");

  // Fetch the GitHub profile.
  let profile;
  try {
    const profileRes = await fetch("https://api.github.com/user", {
      headers: {
        authorization: `Bearer ${token}`,
        accept: "application/vnd.github+json",
        "user-agent": "hyprvector-cloud",
      },
      cache: "no-store",
    });
    profile = await profileRes.json();
  } catch {
    return fail("github_profile");
  }
  if (!profile || !profile.id) return fail("github_profile");

  // Anti-abuse: reject brand-new GitHub accounts (< 30 days old).
  const createdAt = profile.created_at ? Date.parse(profile.created_at) : NaN;
  if (Number.isNaN(createdAt) || Date.now() - createdAt < MIN_ACCOUNT_AGE_MS) {
    return NextResponse.redirect(`${origin}/signup?error=github_account_too_new`);
  }

  const email =
    (profile.email || "").toLowerCase() ||
    `github-${profile.id}@users.noreply.github.com`;

  // Find or create the HyprVector user.
  let user = findUserByGithubId(String(profile.id));
  if (!user) {
    user = findUserByEmail(email);
    if (user) {
      attachGithubId(user.id, String(profile.id));
    } else {
      user = createUser({
        email,
        name: profile.name || profile.login || email.split("@")[0],
        passwordHash: null,
        githubId: String(profile.id),
      });
    }
  }

  const res = NextResponse.redirect(`${origin}/dashboard`);
  res.cookies.set(SESSION_COOKIE, signSession(user.id), {
    httpOnly: true,
    sameSite: "lax",
    path: "/",
    maxAge: SESSION_MAX_AGE,
  });
  res.cookies.set(STATE_COOKIE, "", { httpOnly: true, path: "/", maxAge: 0 });
  return res;
}
