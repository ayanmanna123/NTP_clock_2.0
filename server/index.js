import "dotenv/config";
import http from "node:http";
import crypto from "node:crypto";
import express from "express";
import cors from "cors";
import mongoose from "mongoose";
import { WebSocketServer } from "ws";
import { DYNAMIC_SNAPSHOT_FIELDS, GameSnapshot } from "./models/GameSnapshot.js";

const app = express();
const httpServer = http.createServer(app);
const wss = new WebSocketServer({ server: httpServer, path: "/ws" });
const PORT = Number(process.env.PORT) || 4000;
const MONGODB_URI = (process.env.MONGODB_URI || "").trim();
const ESP32_URL = (process.env.ESP32_URL || "").trim().replace(/\/+$/, "");
const DELETE_PASSWORD = (process.env.DELETE_PASSWORD || "").trim();

function verifyDeletePassword(input) {
  if (!DELETE_PASSWORD || typeof input !== "string" || !input.trim()) return false;
  const a = crypto.createHash("sha256").update(input.trim()).digest();
  const b = crypto.createHash("sha256").update(DELETE_PASSWORD).digest();
  return crypto.timingSafeEqual(a, b);
}

function broadcastWs(payload) {
  const msg = JSON.stringify(payload);
  for (const client of wss.clients) {
    if (client.readyState === 1) {
      client.send(msg);
    }
  }
}

wss.on("connection", (ws, req) => {
  ws.isAlive = true;
  ws.on("pong", () => {
    ws.isAlive = true;
  });
  const ip =
    (req.headers["x-forwarded-for"] || "").toString().split(",")[0].trim() ||
    req.socket?.remoteAddress ||
    "unknown";
  console.log(`[WS] Client connected (total=${wss.clients.size}) | ip=${ip}`);
  ws.send(JSON.stringify({ type: "ws:ready", lastSavedAt }));

  ws.on("close", () => {
    console.log(`[WS] Client disconnected (total=${wss.clients.size})`);
  });
});

// Keepalive ping so Cloudflare/Render proxies don't drop idle WebSocket connections
const wsHeartbeat = setInterval(() => {
  for (const ws of wss.clients) {
    if (!ws.isAlive) {
      ws.terminate();
      continue;
    }
    ws.isAlive = false;
    ws.ping();
  }
}, 25000);
wss.on("close", () => clearInterval(wsHeartbeat));

const DEFAULT_ALLOWED_ORIGINS = [
  "https://ntp-clock-2-0.vercel.app",
  "http://localhost:5173",
  "http://127.0.0.1:5173",
];
const extraOrigins = (process.env.ALLOWED_ORIGINS || "")
  .split(",")
  .map((o) => o.trim().replace(/\/+$/, ""))
  .filter(Boolean);
const allowedOrigins = new Set([...DEFAULT_ALLOWED_ORIGINS, ...extraOrigins]);

app.use(
  cors({
    origin(origin, callback) {
      // Allow requests with no Origin header (ESP32, curl, health checks)
      if (!origin) return callback(null, true);
      const clean = origin.replace(/\/+$/, "");
      if (allowedOrigins.has(clean)) return callback(null, true);
      return callback(new Error(`CORS blocked origin: ${origin}`));
    },
    methods: ["GET", "PUT", "DELETE", "OPTIONS"],
    allowedHeaders: ["Content-Type", "x-delete-password"],
  })
);
app.use(express.json({ limit: "256kb" }));

const MAX_API_LOGS = 200;
const apiLogs = [];
let nextApiLogId = 1;

function getIstTimeWithMs(dateObj = new Date()) {
  const ist = new Date(dateObj.getTime() + 5.5 * 60 * 60 * 1000);
  return `${ist.toISOString().slice(11, 23)} IST`;
}

// Log every incoming API request cleanly (Render Logs + live WebSocket terminal)
app.use((req, res, next) => {
  const start = Date.now();
  const origin = req.headers.origin || "no-origin (ESP32/CLI)";
  const ip =
    (req.headers["x-forwarded-for"] || "").toString().split(",")[0].trim() ||
    req.socket?.remoteAddress ||
    "unknown";

  res.on("finish", () => {
    const ms = Date.now() - start;
    const now = new Date();
    console.log(
      `[API] ${now.toISOString()} | ${req.method} ${req.originalUrl} -> ${res.statusCode} (${ms}ms) | origin=${origin} | ip=${ip}`
    );

    // Avoid self-logging /api/logs polls
    if (req.originalUrl.startsWith("/api/logs")) return;

    const caller =
      req.body?.source === "esp32"
        ? "esp32"
        : req.headers.origin
        ? "browser"
        : "esp32/cli";
    const entry = {
      id: `srv-${now.getTime()}-${nextApiLogId++}`,
      ts: now.toISOString(),
      tsIST: getIstTimeWithMs(now),
      channel: "BACKEND",
      caller,
      method: req.method,
      path: req.originalUrl,
      status: res.statusCode,
      durationMs: ms,
      ok: res.statusCode >= 200 && res.statusCode < 400,
      ip,
      bytes: Number(res.getHeader("content-length")) || null,
    };
    apiLogs.push(entry);
    if (apiLogs.length > MAX_API_LOGS) apiLogs.shift();
    broadcastWs({ type: "api:log", log: entry });
  });
  next();
});

let mongoError = "";
let lastSavedAt = null;

function isPlaceholderUri(uri) {
  return !uri || uri.includes("<username>") || uri.includes("<password>") || uri.includes("<cluster>");
}

const IST_OFFSET_MS = 5.5 * 60 * 60 * 1000;

function getIstDateKey(dateObj = new Date()) {
  return new Date(dateObj.getTime() + IST_OFFSET_MS).toISOString().slice(0, 10);
}

function getIstTimestamp(dateObj = new Date()) {
  const ist = new Date(dateObj.getTime() + IST_OFFSET_MS);
  return `${ist.toISOString().replace("T", " ").slice(0, 19)} IST`;
}

function pickDynamicFields(raw) {
  const clean = {};
  for (const key of DYNAMIC_SNAPSHOT_FIELDS) {
    const val = Number(raw?.[key]);
    if (Number.isFinite(val)) {
      clean[key] = val;
    }
  }
  return clean;
}

async function countTotalEntries() {
  const res = await GameSnapshot.aggregate([
    { $project: { count: { $size: { $ifNull: ["$entries", []] } } } },
    { $group: { _id: null, total: { $sum: "$count" } } },
  ]);
  return res[0]?.total || 0;
}

async function appendDailySnapshot({ payload, source, espUrl }) {
  const dynamic = pickDynamicFields(payload);
  if (Object.keys(dynamic).length === 0) {
    const err = new Error("No valid dynamic snapshot fields provided");
    err.statusCode = 400;
    throw err;
  }

  const now = new Date();
  const dateKey = getIstDateKey(now);
  const istLabel = getIstTimestamp(now);
  const cleanEspUrl = String(espUrl || "").trim().slice(0, 128);
  const entry = {
    _id: new mongoose.Types.ObjectId(),
    recordedAt: now,
    recordedAtIST: istLabel,
    source,
    ...dynamic,
  };

  const setFields = { updatedAt: now, updatedAtIST: istLabel };
  if (cleanEspUrl) setFields.espUrl = cleanEspUrl;

  const doc = await GameSnapshot.findOneAndUpdate(
    { date: dateKey },
    {
      $setOnInsert: { date: dateKey },
      $set: setFields,
      $push: { entries: entry },
    },
    { upsert: true, new: true }
  ).lean();

  const createdNewDay = (doc?.entries?.length || 0) === 1;
  const [totalSnapshots, totalDays] = await Promise.all([
    countTotalEntries().catch(() => null),
    GameSnapshot.countDocuments().catch(() => null),
  ]);
  lastSavedAt = now;

  broadcastWs({
    type: "snapshot:created",
    date: dateKey,
    snapshot: { ...entry, date: dateKey, espUrl: doc?.espUrl || cleanEspUrl },
    totalSnapshots,
    totalDays,
    lastSavedAt: now,
  });

  return { doc, entry, dateKey, createdNewDay, totalSnapshots, totalDays };
}

let mongoRetryTimer = null;

async function connectMongo() {
  if (isPlaceholderUri(MONGODB_URI)) {
    mongoError = "MONGODB_URI is not configured yet. Edit server/.env with your real MongoDB URI.";
    console.warn(`[DB] ${mongoError}`);
    return;
  }
  try {
    await mongoose.connect(MONGODB_URI);
    mongoError = "";
    if (mongoRetryTimer) {
      clearTimeout(mongoRetryTimer);
      mongoRetryTimer = null;
    }
    console.log("[DB] Connected to MongoDB successfully.");

    // Remove any legacy single-snapshot documents that predate the daily bucket schema
    const legacy = await GameSnapshot.deleteMany({ entries: { $exists: false } });
    if (legacy.deletedCount > 0) {
      console.log(`[DB] Deleted ${legacy.deletedCount} legacy single-snapshot document(s).`);
    }
    await GameSnapshot.syncIndexes();

    // Backfill human-readable IST strings on any existing daily docs/entries missing them
    const missingIst = await GameSnapshot.find({
      $or: [
        { updatedAtIST: { $in: [null, ""] } },
        { updatedAtIST: { $exists: false } },
        { "entries.recordedAtIST": { $in: [null, ""] } },
        { "entries.recordedAtIST": { $exists: false } },
      ],
    });
    for (const doc of missingIst) {
      let changed = false;
      if (!doc.updatedAtIST && doc.updatedAt) {
        doc.updatedAtIST = getIstTimestamp(new Date(doc.updatedAt));
        changed = true;
      }
      for (const e of doc.entries || []) {
        if (!e.recordedAtIST && e.recordedAt) {
          e.recordedAtIST = getIstTimestamp(new Date(e.recordedAt));
          changed = true;
        }
      }
      if (changed) await doc.save();
    }

    const latest = await GameSnapshot.findOne({}, { updatedAt: 1, entries: { $slice: -1 } })
      .sort({ date: -1 })
      .lean();
    const lastEntryTime = latest?.entries?.[0]?.recordedAt || latest?.updatedAt;
    if (lastEntryTime) lastSavedAt = lastEntryTime;
  } catch (err) {
    mongoError = err.message || "MongoDB connection failed";
    console.error("[DB] Connection error:", mongoError);
    if (!mongoRetryTimer) {
      mongoRetryTimer = setTimeout(() => {
        mongoRetryTimer = null;
        connectMongo();
      }, 10000);
    }
  }
}

function requireDb(res) {
  if (mongoose.connection.readyState !== 1) {
    res.status(503).json({
      ok: false,
      error: mongoError || "MongoDB is not connected.",
    });
    return false;
  }
  return true;
}

function getRangeCutoff(range) {
  const now = Date.now();
  switch (range) {
    case "1h":
      return new Date(now - 60 * 60 * 1000);
    case "6h":
      return new Date(now - 6 * 60 * 60 * 1000);
    case "24h":
      return new Date(now - 24 * 60 * 60 * 1000);
    case "7d":
      return new Date(now - 7 * 24 * 60 * 60 * 1000);
    case "all":
    default:
      return null;
  }
}

function downsample(items, maxPoints) {
  if (items.length <= maxPoints) return items;
  const step = (items.length - 1) / (maxPoints - 1);
  const out = [];
  for (let i = 0; i < maxPoints; i++) {
    out.push(items[Math.round(i * step)]);
  }
  return out;
}

// Recent backend API logs for the live web terminal
app.get("/api/logs", (_req, res) => {
  res.json({ ok: true, logs: apiLogs });
});

app.delete("/api/logs", (_req, res) => {
  apiLogs.length = 0;
  broadcastWs({ type: "api:logs:cleared" });
  res.json({ ok: true });
});

// Health & status
app.get("/api/health", async (_req, res) => {
  const mongoConnected = mongoose.connection.readyState === 1;
  let totalSnapshots = 0;
  let totalDays = 0;
  if (mongoConnected) {
    try {
      [totalSnapshots, totalDays] = await Promise.all([
        countTotalEntries(),
        GameSnapshot.countDocuments(),
      ]);
    } catch {
      totalSnapshots = 0;
      totalDays = 0;
    }
  }
  res.json({
    ok: true,
    mongoConnected,
    mongoConfigured: !isPlaceholderUri(MONGODB_URI),
    mongoError,
    totalSnapshots,
    totalDays,
    lastSavedAt,
    esp32AutoPoll: Boolean(ESP32_URL),
    storageMode: "daily-bucket-put",
    timezone: "IST (UTC+5:30)",
  });
});

// Append one compact dynamic snapshot into today's IST daily document (upsert creates the day doc if missing)
app.put("/api/game-snapshots", async (req, res) => {
  if (!requireDb(res)) return;
  try {
    const payload = req.body?.data && typeof req.body.data === "object" ? req.body.data : req.body;
    if (!payload || typeof payload !== "object") {
      return res.status(400).json({ ok: false, error: "Invalid snapshot payload" });
    }
    const allowedSources = ["browser", "server", "esp32"];
    const source = allowedSources.includes(req.body?.source) ? req.body.source : "browser";
    const espUrl = req.body?.espUrl || payload.espUrl || "";

    const { doc, entry, dateKey, createdNewDay } = await appendDailySnapshot({
      payload,
      source,
      espUrl,
    });

    console.log(
      `[SNAPSHOT] ${createdNewDay ? "CREATED" : "UPDATED"} day=${dateKey} | entries=${doc.entries.length} | source=${source} | lvl=${entry.level ?? "?"} | ep=${entry.ep ?? "?"} | score=${entry.score ?? "?"} | best=${entry.best ?? "?"}`
    );

    res.status(createdNewDay ? 201 : 200).json({
      ok: true,
      date: dateKey,
      created: createdNewDay,
      dayEntries: doc.entries.length,
      id: entry._id,
      recordedAt: entry.recordedAt,
    });
  } catch (err) {
    const status = err.statusCode || 500;
    res.status(status).json({ ok: false, error: err.message || "Failed to save snapshot" });
  }
});

// Query chronological timeline entries flattened from daily IST documents
app.get("/api/game-snapshots", async (req, res) => {
  if (!requireDb(res)) return;
  try {
    const range = String(req.query.range || "24h");
    const limit = Math.min(1000, Math.max(20, Number(req.query.limit) || 400));
    const cutoff = getRangeCutoff(range);
    const query = cutoff ? { date: { $gte: getIstDateKey(cutoff) } } : {};

    const dailyDocs = await GameSnapshot.find(query).sort({ date: 1 }).lean();
    const flat = [];
    for (const day of dailyDocs) {
      for (const e of day.entries || []) {
        const ts = e.recordedAt ? new Date(e.recordedAt) : null;
        if (cutoff && ts && ts < cutoff) continue;
        flat.push({ ...e, date: day.date, espUrl: day.espUrl || "" });
      }
    }
    flat.sort((a, b) => new Date(a.recordedAt) - new Date(b.recordedAt));

    const totalInRange = flat.length;
    const snapshots = downsample(flat, limit);

    res.json({
      ok: true,
      range,
      totalDays: dailyDocs.length,
      totalInRange,
      returned: snapshots.length,
      snapshots,
    });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to load timeline" });
  }
});

// Summary list of every IST daily bucket document (for Daily Breakdown table & Calendar view)
app.get("/api/days", async (_req, res) => {
  if (!requireDb(res)) return;
  try {
    const docs = await GameSnapshot.find({}).sort({ date: -1 }).lean();
    const days = docs.map((doc) => {
      const entries = Array.isArray(doc.entries) ? doc.entries : [];
      let minWr = Infinity;
      let maxWr = -Infinity;
      let bestScore = -Infinity;
      let maxLevel = -Infinity;
      let sumAvgR = 0;
      let countAvgR = 0;

      for (const e of entries) {
        if (Number.isFinite(e.winRate)) {
          if (e.winRate < minWr) minWr = e.winRate;
          if (e.winRate > maxWr) maxWr = e.winRate;
        }
        if (Number.isFinite(e.best) && e.best > bestScore) bestScore = e.best;
        if (Number.isFinite(e.level) && e.level > maxLevel) maxLevel = e.level;
        if (Number.isFinite(e.avgR)) {
          sumAvgR += e.avgR;
          countAvgR++;
        }
      }
      const lastEntry = entries.length > 0 ? entries[entries.length - 1] : null;
      return {
        date: doc.date,
        entryCount: entries.length,
        minWinRate: Number.isFinite(minWr) ? minWr : null,
        maxWinRate: Number.isFinite(maxWr) ? maxWr : null,
        lastWinRate: Number.isFinite(lastEntry?.winRate) ? lastEntry.winRate : null,
        bestScore: Number.isFinite(bestScore) ? bestScore : null,
        maxLevel: Number.isFinite(maxLevel) ? maxLevel : null,
        lastEpisodes: Number.isFinite(lastEntry?.ep) ? lastEntry.ep : null,
        avgReward: countAvgR > 0 ? Number((sumAvgR / countAvgR).toFixed(2)) : null,
        espUrl: doc.espUrl || "",
        updatedAt: doc.updatedAt || lastEntry?.recordedAt || null,
        updatedAtIST: doc.updatedAtIST || lastEntry?.recordedAtIST || "",
      };
    });
    res.json({ ok: true, days });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to load daily summaries" });
  }
});

// Full entries for a single IST day ("YYYY-MM-DD") for side-by-side day comparison
app.get("/api/days/:date", async (req, res) => {
  if (!requireDb(res)) return;
  const dateKey = String(req.params.date || "");
  if (!/^\d{4}-\d{2}-\d{2}$/.test(dateKey)) {
    return res.status(400).json({ ok: false, error: "Invalid date format (expected YYYY-MM-DD)" });
  }
  try {
    const doc = await GameSnapshot.findOne({ date: dateKey }).lean();
    if (!doc) {
      return res.json({ ok: true, date: dateKey, entries: [] });
    }
    const entries = (doc.entries || [])
      .map((e) => ({ ...e, date: doc.date, espUrl: doc.espUrl || "" }))
      .sort((a, b) => new Date(a.recordedAt) - new Date(b.recordedAt));
    res.json({ ok: true, date: doc.date, updatedAtIST: doc.updatedAtIST || "", entries });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to load day entries" });
  }
});

// Clear stored history (protected by DELETE_PASSWORD in server/.env)
app.delete("/api/game-snapshots", async (req, res) => {
  if (!requireDb(res)) return;
  if (!DELETE_PASSWORD) {
    return res.status(503).json({
      ok: false,
      error: "DELETE_PASSWORD is not configured on the backend (.env).",
    });
  }
  const provided =
    typeof req.headers["x-delete-password"] === "string"
      ? req.headers["x-delete-password"]
      : typeof req.body?.password === "string"
      ? req.body.password
      : "";
  if (!verifyDeletePassword(provided)) {
    return res.status(403).json({ ok: false, error: "Incorrect password." });
  }
  try {
    const result = await GameSnapshot.deleteMany({});
    lastSavedAt = null;
    broadcastWs({ type: "snapshots:cleared", deleted: result.deletedCount, totalDays: 0 });
    res.json({ ok: true, deleted: result.deletedCount });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to clear snapshots" });
  }
});

// Optional server-side 15m ESP32 poller (runs if ESP32_URL is configured in .env)
async function pollEspAndSave() {
  if (!ESP32_URL || mongoose.connection.readyState !== 1) return;
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 3000);
  try {
    const resp = await fetch(`${ESP32_URL}/game/status`, { signal: controller.signal });
    if (!resp.ok) return;
    const data = await resp.json();
    const { entry, dateKey, createdNewDay } = await appendDailySnapshot({
      payload: data,
      source: "server",
      espUrl: ESP32_URL,
    });
    console.log(
      `[POLL] ${createdNewDay ? "CREATED" : "UPDATED"} day=${dateKey} (lvl=${entry.level}, ep=${entry.ep}, best=${entry.best})`
    );
  } catch (err) {
    console.warn(`[POLL] Could not reach ESP32 (${ESP32_URL}): ${err.message}`);
  } finally {
    clearTimeout(timeout);
  }
}

// Clean JSON error handler for malformed JSON bodies and CORS rejections
app.use((err, _req, res, _next) => {
  if (err?.type === "entity.parse.failed") {
    return res.status(400).json({ ok: false, error: "Malformed JSON body" });
  }
  if (typeof err?.message === "string" && err.message.startsWith("CORS blocked")) {
    return res.status(403).json({ ok: false, error: err.message });
  }
  return res.status(500).json({ ok: false, error: err?.message || "Internal server error" });
});

httpServer.listen(PORT, () => {
  console.log(`[API] Backend listening on http://localhost:${PORT} (WebSocket at /ws)`);
  if (ESP32_URL) {
    console.log(`[POLL] Auto-polling ${ESP32_URL}/game/status every 15m`);
    setInterval(pollEspAndSave, 15 * 60 * 1000);
  }
});
connectMongo();
