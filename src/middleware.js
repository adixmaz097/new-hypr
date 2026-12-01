import { NextResponse } from "next/server";

/*
 * Edge middleware — protects /dashboard: unauthenticated visitors are
 * redirected to /login. The edge runtime has no node:crypto, so the HMAC
 * session check uses Web Crypto with the identical token format:
 *   token = base64url({uid, exp}) + "." + base64url(HMAC-SHA256(body, AUTH_SECRET))
 */

const SECRET = process.env.AUTH_SECRET || "hv-dev-secret-change-me-in-production";

async function verifySessionEdge(token) {
  try {
    const [body, sig] = String(token || "").split(".");
    if (!body || !sig) return null;

    const enc = new TextEncoder();
    const key = await crypto.subtle.importKey(
      "raw",
      enc.encode(SECRET),
      { name: "HMAC", hash: "SHA-256" },
      false,
      ["sign"]
    );
    const mac = new Uint8Array(await crypto.subtle.sign("HMAC", key, enc.encode(body)));
    const actual = Uint8Array.from(atob(sig.replace(/-/g, "+").replace(/_/g, "/")), (c) => c.charCodeAt(0));
    if (actual.length !== mac.length) return null;
    for (let i = 0; i < mac.length; i += 1) {
      if (mac[i] !== actual[i]) return null;
    }

    const payload = JSON.parse(
      new TextDecoder().decode(Uint8Array.from(atob(body.replace(/-/g, "+").replace(/_/g, "/")), (c) => c.charCodeAt(0)))
    );
    if (!payload?.uid || typeof payload.exp !== "number") return null;
    if (payload.exp < Math.floor(Date.now() / 1000)) return null;
    return payload;
  } catch {
    return null;
  }
}

export async function middleware(request) {
  const token = request.cookies.get("hv_session")?.value;
  const session = await verifySessionEdge(token);
  if (!session) {
    const login = new URL("/login", request.url);
    login.searchParams.set("next", request.nextUrl.pathname);
    return NextResponse.redirect(login);
  }
  return NextResponse.next();
}

export const config = {
  matcher: ["/dashboard/:path*", "/dashboard"],
};
