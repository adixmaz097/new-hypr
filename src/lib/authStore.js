import fs from "fs";
import path from "path";
import crypto from "crypto";

/*
 * HyprVector auth data store — data/auth_db.json
 * users:   [{ id, email, name, passwordHash, githubId, plan, vectorLimit, vectorsUsed, createdAt }]
 * apiKeys: [{ id, userId, name, keyPrefix, keyHash, active, createdAt, lastUsedAt }]
 *
 * Node.js built-in crypto only:
 *  - passwords: scryptSync + 16-byte random salt + timingSafeEqual
 *  - API keys:  "hv-sk-" + 48 hex, stored ONLY as SHA-256 hash + 12-char prefix
 */

const DATA_DIR = path.join(process.cwd(), "data");
const DB_FILE = path.join(DATA_DIR, "auth_db.json");
const LEGACY_FILE = path.join(DATA_DIR, "keys.json");

/* ---------- email rules ---------- */

const EMAIL_RE = /^[^\s@]+@[^\s@]+\.[^\s@]+$/;

const DISPOSABLE_DOMAINS = new Set([
  "mailinator.com", "mailinator.net", "tempmail.com", "temp-mail.org",
  "temp-mail.io", "guerrillamail.com", "guerrillamailblock.com", "grr.la",
  "10minutemail.com", "10minutemail.net", "yopmail.com", "yopmail.fr",
  "trashmail.com", "trashmail.me", "throwawaymail.com", "getnada.com",
  "sharklasers.com", "dispostable.com", "maildrop.cc", "mailnesia.com",
  "fakeinbox.com", "mailcatch.com", "mytemp.email", "tempail.com",
  "burnermail.io", "mintemail.com", "getairmail.com", "mail.tm",
  "moakt.cc", "discard.email", "emailondeck.com", "inboxkitten.com",
]);

export function validateEmail(email) {
  return EMAIL_RE.test(String(email || "").trim());
}

export function isDisposableEmail(email) {
  const domain = String(email || "").trim().toLowerCase().split("@")[1] || "";
  return DISPOSABLE_DOMAINS.has(domain);
}

/* ---------- password hashing (scrypt + timingSafeEqual) ---------- */

export function hashPassword(password) {
  const salt = crypto.randomBytes(16);
  const hash = crypto.scryptSync(String(password), salt, 64);
  return `scrypt:${salt.toString("hex")}:${hash.toString("hex")}`;
}

export function verifyPassword(password, stored) {
  try {
    const [scheme, saltHex, hashHex] = String(stored || "").split(":");
    if (scheme !== "scrypt" || !saltHex || !hashHex) return false;
    const expected = Buffer.from(hashHex, "hex");
    const actual = crypto.scryptSync(String(password), Buffer.from(saltHex, "hex"), expected.length);
    return crypto.timingSafeEqual(actual, expected);
  } catch {
    return false;
  }
}

/* ---------- store plumbing ---------- */

function emptyDb() {
  return { users: [], apiKeys: [] };
}

function migrateLegacy(db) {
  // One-time import of the old keys.json user/key pairs (plaintext keys are
  // re-stored as hashes so they keep working against the new API).
  try {
    if (!fs.existsSync(LEGACY_FILE)) return db;
    const raw = JSON.parse(fs.readFileSync(LEGACY_FILE, "utf8"));
    const users = Array.isArray(raw) ? raw : Array.isArray(raw.users) ? raw.users : [];
    for (const u of users) {
      if (!u || !u.email) continue;
      if (db.users.some((x) => x.email === u.email)) continue;
      const id = String(u.userId || crypto.randomBytes(4).toString("hex"));
      db.users.push({
        id,
        email: u.email,
        name: u.email.split("@")[0],
        passwordHash: null,
        githubId: null,
        plan: u.plan || "free",
        vectorLimit: u.vectorLimit || 25000,
        vectorsUsed: u.vectorsUsed || 0,
        createdAt: u.createdAt || new Date().toISOString(),
      });
      if (u.apiKey && !u.revoked) {
        db.apiKeys.push({
          id: crypto.randomBytes(6).toString("hex"),
          userId: id,
          name: "Migrated key",
          keyPrefix: String(u.apiKey).slice(0, 12),
          keyHash: sha256(String(u.apiKey)),
          active: true,
          createdAt: u.createdAt || new Date().toISOString(),
          lastUsedAt: null,
        });
      }
    }
  } catch {
    /* legacy import is best-effort */
  }
  return db;
}

function ensureDb() {
  if (!fs.existsSync(DATA_DIR)) fs.mkdirSync(DATA_DIR, { recursive: true });
  if (!fs.existsSync(DB_FILE)) {
    const db = migrateLegacy(emptyDb());
    fs.writeFileSync(DB_FILE, JSON.stringify(db, null, 2));
  }
}

function readDb() {
  ensureDb();
  try {
    const raw = JSON.parse(fs.readFileSync(DB_FILE, "utf8"));
    return {
      users: Array.isArray(raw.users) ? raw.users : [],
      apiKeys: Array.isArray(raw.apiKeys) ? raw.apiKeys : [],
    };
  } catch {
    return emptyDb();
  }
}

function writeDb(db) {
  ensureDb();
  fs.writeFileSync(DB_FILE, JSON.stringify(db, null, 2));
}

function sha256(value) {
  return crypto.createHash("sha256").update(String(value)).digest("hex");
}

/* ---------- users ---------- */

export function findUserById(id) {
  const v = String(id || "");
  return readDb().users.find((u) => u.id === v) || null;
}

export function findUserByEmail(email) {
  const e = String(email || "").trim().toLowerCase();
  return readDb().users.find((u) => u.email === e) || null;
}

export function findUserByGithubId(githubId) {
  const g = String(githubId || "");
  return readDb().users.find((u) => String(u.githubId || "") === g) || null;
}

export function createUser({ email, name, passwordHash, githubId, googleId }) {
  const db = readDb();
  const e = String(email || "").trim().toLowerCase();
  const user = {
    id: crypto.randomBytes(4).toString("hex"),
    email: e,
    name: name || e.split("@")[0],
    passwordHash: passwordHash || null,
    githubId: githubId ? String(githubId) : null,
    googleId: googleId ? String(googleId) : null,
    plan: "free",
    vectorLimit: 25000,
    vectorsUsed: 0,
    createdAt: new Date().toISOString(),
  };
  db.users.push(user);
  writeDb(db);
  return user;
}

export function attachGithubId(userId, githubId) {
  const db = readDb();
  const user = db.users.find((u) => u.id === String(userId || ""));
  if (!user) return null;
  user.githubId = String(githubId);
  writeDb(db);
  return user;
}

export function attachGoogleId(userId, googleId) {
  const db = readDb();
  const user = db.users.find((u) => u.id === String(userId || ""));
  if (!user) return null;
  user.googleId = String(googleId);
  writeDb(db);
  return user;
}

/*
 * Find-or-create for OAuth providers (Google / GitHub). Matches by provider
 * id first, then by email — provider ids are merged onto the existing
 * account so the same email never becomes two users.
 */
export function findOrCreateOAuthUser({ email, name, googleId, githubId }) {
  const db = readDb();
  const e = String(email || "").trim().toLowerCase();
  const g = googleId ? String(googleId) : null;
  const gh = githubId ? String(githubId) : null;

  // 1) match by provider id
  let user = null;
  if (g) user = db.users.find((u) => String(u.googleId || "") === g) || null;
  if (!user && gh) user = db.users.find((u) => String(u.githubId || "") === gh) || null;

  // 2) match by email — merge provider ids onto the existing account
  if (!user && e) user = db.users.find((u) => u.email === e) || null;

  if (user) {
    let changed = false;
    if (g && String(user.googleId || "") !== g) {
      user.googleId = g;
      changed = true;
    }
    if (gh && String(user.githubId || "") !== gh) {
      user.githubId = gh;
      changed = true;
    }
    if (changed) writeDb(db);
    return user;
  }

  // 3) brand-new account
  return createUser({ email: e, name, passwordHash: null, githubId: gh, googleId: g });
}

export function publicUser(user) {
  if (!user) return null;
  return {
    id: user.id,
    userId: user.id,
    email: user.email,
    name: user.name,
    plan: user.plan,
    vectorLimit: user.vectorLimit,
    vectorsUsed: user.vectorsUsed,
    githubLinked: !!user.githubId,
    createdAt: user.createdAt,
  };
}

export function addVectorsUsed(userId, count) {
  const db = readDb();
  const user = db.users.find((u) => u.id === String(userId || ""));
  if (!user) return null;
  user.vectorsUsed = (user.vectorsUsed || 0) + Math.max(0, count | 0);
  writeDb(db);
  return user;
}

/* ---------- API keys ---------- */

export function newRawApiKey() {
  return "hv-sk-" + crypto.randomBytes(24).toString("hex");
}

export function createApiKey(userId, name) {
  const db = readDb();
  const user = db.users.find((u) => u.id === String(userId || ""));
  if (!user) return null;
  const rawKey = newRawApiKey();
  const record = {
    id: crypto.randomBytes(6).toString("hex"),
    userId: user.id,
    name: String(name || "").trim().slice(0, 60) || "Default key",
    keyPrefix: rawKey.slice(0, 12),
    keyHash: sha256(rawKey),
    active: true,
    createdAt: new Date().toISOString(),
    lastUsedAt: null,
  };
  db.apiKeys.push(record);
  writeDb(db);
  return { record, rawKey };
}

export function listApiKeys(userId) {
  return readDb()
    .apiKeys.filter((k) => k.userId === String(userId || ""))
    .map(publicKeyMeta);
}

export function publicKeyMeta(key) {
  if (!key) return null;
  return {
    id: key.id,
    name: key.name,
    keyPrefix: key.keyPrefix,
    active: key.active,
    createdAt: key.createdAt,
    lastUsedAt: key.lastUsedAt,
  };
}

export function findKeyByRaw(rawKey) {
  const hash = sha256(String(rawKey || "").trim());
  return readDb().apiKeys.find((k) => k.keyHash === hash) || null;
}

export function revokeApiKeyById(id, userId) {
  const db = readDb();
  const key = db.apiKeys.find((k) => k.id === String(id || "") && k.userId === String(userId || ""));
  if (!key) return false;
  key.active = false;
  writeDb(db);
  return true;
}

export function revokeAllApiKeys(userId) {
  const db = readDb();
  let n = 0;
  for (const k of db.apiKeys) {
    if (k.userId === String(userId || "") && k.active) {
      k.active = false;
      n += 1;
    }
  }
  writeDb(db);
  return n;
}

export function touchKey(id) {
  const db = readDb();
  const key = db.apiKeys.find((k) => k.id === String(id || ""));
  if (!key) return;
  key.lastUsedAt = new Date().toISOString();
  writeDb(db);
}
