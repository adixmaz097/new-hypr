import fs from "fs";
import path from "path";
import crypto from "crypto";

const DATA_DIR = path.join(process.cwd(), "data");
const KEYS_FILE = path.join(DATA_DIR, "keys.json");

function ensureStore() {
  if (!fs.existsSync(DATA_DIR)) fs.mkdirSync(DATA_DIR, { recursive: true });
  if (!fs.existsSync(KEYS_FILE)) {
    fs.writeFileSync(KEYS_FILE, JSON.stringify({ users: [] }, null, 2));
  }
}

export function readUsers() {
  ensureStore();
  try {
    const raw = JSON.parse(fs.readFileSync(KEYS_FILE, "utf8"));
    if (Array.isArray(raw)) return raw;
    return Array.isArray(raw.users) ? raw.users : [];
  } catch {
    return [];
  }
}

function writeUsers(users) {
  ensureStore();
  fs.writeFileSync(KEYS_FILE, JSON.stringify({ users }, null, 2));
}

export function newApiKey() {
  // "hv-sk-" + 32 random hex chars
  return "hv-sk-" + crypto.randomBytes(16).toString("hex");
}

export function findUserByEmail(email) {
  const e = String(email || "").trim().toLowerCase();
  return readUsers().find((u) => u.email === e) || null;
}

export function findUserByApiKey(apiKey) {
  const k = String(apiKey || "").trim();
  return readUsers().find((u) => u.apiKey === k && !u.revoked) || null;
}

export function findUserByUserId(userId) {
  const id = String(userId || "").trim();
  return readUsers().find((u) => u.userId === id) || null;
}

export function publicUser(user) {
  if (!user) return null;
  return {
    userId: user.userId,
    email: user.email,
    apiKey: user.apiKey,
    plan: user.plan,
    vectorLimit: user.vectorLimit,
    vectorsUsed: user.vectorsUsed,
    revoked: !!user.revoked,
    createdAt: user.createdAt,
  };
}

export function upsertUser(email) {
  const e = String(email || "").trim().toLowerCase();
  const users = readUsers();
  let user = users.find((u) => u.email === e);
  if (user) {
    // Rotate the key on every "create" — acts as create + regenerate.
    user.apiKey = newApiKey();
    user.revoked = false;
  } else {
    user = {
      userId: crypto.randomBytes(4).toString("hex"),
      email: e,
      apiKey: newApiKey(),
      plan: "free",
      vectorLimit: 25000,
      vectorsUsed: 0,
      revoked: false,
      createdAt: new Date().toISOString(),
    };
    users.push(user);
  }
  writeUsers(users);
  return user;
}

export function regenerateApiKey(userId) {
  const users = readUsers();
  const user = users.find((u) => u.userId === String(userId || ""));
  if (!user) return null;
  user.apiKey = newApiKey();
  user.revoked = false;
  writeUsers(users);
  return user;
}

export function revokeApiKey(userId) {
  const users = readUsers();
  const user = users.find((u) => u.userId === String(userId || ""));
  if (!user) return null;
  user.revoked = true;
  user.apiKey = null;
  writeUsers(users);
  return user;
}

export function addVectorsUsed(userId, count) {
  const users = readUsers();
  const user = users.find((u) => u.userId === String(userId || ""));
  if (!user) return null;
  user.vectorsUsed = (user.vectorsUsed || 0) + Math.max(0, count | 0);
  writeUsers(users);
  return user;
}
