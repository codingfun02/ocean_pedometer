const path = require("path");
require("dotenv").config({ path: path.join(__dirname, "..", ".env") });
require("dotenv").config({
  path: path.join(__dirname, "..", "atlas-credentials.env"),
  override: true,
});

const DEFAULT_DB = "ocean_pedometer";
const LOCAL_URI = "mongodb://127.0.0.1:27017/ocean_pedometer";

function hasAtlasConfig() {
  if (process.env.USE_MEMORY_DB === "1") return false;
  return Boolean(
    process.env.MONGODB_URI?.startsWith("mongodb+srv://") ||
      (process.env.MONGODB_USERNAME && process.env.MONGODB_PASSWORD)
  );
}

function hostFromUri(uri) {
  try {
    return new URL(uri).host;
  } catch {
    return "(unknown)";
  }
}

function ensureDbName(uri) {
  const parsed = new URL(uri);
  if (!parsed.pathname || parsed.pathname === "/") {
    parsed.pathname = `/${DEFAULT_DB}`;
  }
  if (!parsed.searchParams.has("retryWrites")) {
    parsed.searchParams.set("retryWrites", "true");
  }
  if (!parsed.searchParams.has("w")) {
    parsed.searchParams.set("w", "majority");
  }
  return parsed.toString();
}

function mongoUri() {
  if (process.env.USE_MEMORY_DB === "1") {
    return LOCAL_URI; // will fail local then fall back to memory
  }

  const user = process.env.MONGODB_USERNAME;
  const pass = process.env.MONGODB_PASSWORD;
  const raw = process.env.MONGODB_URI;

  if (user && pass && raw?.startsWith("mongodb+srv://")) {
    const parsed = new URL(raw);
    parsed.username = user;
    parsed.password = pass;
    return ensureDbName(parsed.toString());
  }

  if (raw) return ensureDbName(raw);
  return LOCAL_URI;
}

function mongoLogLabel(uri) {
  const kind = uri.startsWith("mongodb+srv://") ? "Atlas" : "MongoDB";
  return `${kind} ${hostFromUri(uri)} / ${DEFAULT_DB}`;
}

module.exports = {
  DEFAULT_DB,
  LOCAL_URI,
  hasAtlasConfig,
  mongoUri,
  mongoLogLabel,
};
