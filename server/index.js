import "dotenv/config";
import http from "node:http";
import express from "express";
import cors from "cors";
import mongoose from "mongoose";
import { WebSocketServer } from "ws";
import { GameSnapshot } from "./models/GameSnapshot.js";

const app = express();
const httpServer = http.createServer(app);
const wss = new WebSocketServer({ server: httpServer, path: "/ws" });
const PORT = Number(process.env.PORT) || 4000;
const MONGODB_URI = (process.env.MONGODB_URI || "").trim();
const ESP32_URL = (process.env.ESP32_URL || "").trim().replace(/\/+$/, "");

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
    methods: ["GET", "POST", "DELETE", "OPTIONS"],
    allowedHeaders: ["Content-Type"],
  })
);
app.use(express.json({ limit: "256kb" }));

// Log every incoming API request cleanly (visible in Render Logs & local console)
app.use((req, res, next) => {
  const start = Date.now();
  const origin = req.headers.origin || "no-origin (ESP32/CLI)";
  const ip =
    (req.headers["x-forwarded-for"] || "").toString().split(",")[0].trim() ||
    req.socket?.remoteAddress ||
    "unknown";

  res.on("finish", () => {
    const ms = Date.now() - start;
    console.log(
      `[API] ${new Date().toISOString()} | ${req.method} ${req.originalUrl} -> ${res.statusCode} (${ms}ms) | origin=${origin} | ip=${ip}`
    );
  });
  next();
});

let mongoError = "";
let lastSavedAt = null;

function isPlaceholderUri(uri) {
  return !uri || uri.includes("<username>") || uri.includes("<password>") || uri.includes("<cluster>");
}

async function connectMongo() {
  if (isPlaceholderUri(MONGODB_URI)) {
    mongoError = "MONGODB_URI is not configured yet. Edit server/.env with your real MongoDB URI.";
    console.warn(`[DB] ${mongoError}`);
    return;
  }
  try {
    await mongoose.connect(MONGODB_URI);
    mongoError = "";
    console.log("[DB] Connected to MongoDB successfully.");
    const latest = await GameSnapshot.findOne({}, { recordedAt: 1 }).sort({ recordedAt: -1 }).lean();
    if (latest?.recordedAt) lastSavedAt = latest.recordedAt;
  } catch (err) {
    mongoError = err.message || "MongoDB connection failed";
    console.error("[DB] Connection error:", mongoError);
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

// Health & status
app.get("/api/health", async (_req, res) => {
  const mongoConnected = mongoose.connection.readyState === 1;
  let totalSnapshots = 0;
  if (mongoConnected) {
    try {
      totalSnapshots = await GameSnapshot.countDocuments();
    } catch {
      totalSnapshots = 0;
    }
  }
  res.json({
    ok: true,
    mongoConnected,
    mongoConfigured: !isPlaceholderUri(MONGODB_URI),
    mongoError,
    totalSnapshots,
    lastSavedAt,
    esp32AutoPoll: Boolean(ESP32_URL),
  });
});

// Store one full game snapshot (called every 30s from React or server poller)
app.post("/api/game-snapshots", async (req, res) => {
  if (!requireDb(res)) return;
  try {
    const payload = req.body?.data && typeof req.body.data === "object" ? req.body.data : req.body;
    if (!payload || typeof payload !== "object") {
      return res.status(400).json({ ok: false, error: "Invalid snapshot payload" });
    }
    const allowedSources = ["browser", "server", "esp32"];
    const source = allowedSources.includes(req.body?.source) ? req.body.source : "browser";
    const doc = await GameSnapshot.create({
      ...payload,
      espUrl: req.body?.espUrl || payload.espUrl || "",
      source,
      recordedAt: new Date(),
    });
    lastSavedAt = doc.recordedAt;
    const totalSnapshots = await GameSnapshot.countDocuments().catch(() => null);
    console.log(
      `[SNAPSHOT] source=${source} | lvl=${payload.level ?? "?"} | ep=${payload.ep ?? "?"} | score=${payload.score ?? "?"} | best=${payload.best ?? "?"} | id=${doc._id}`
    );
    broadcastWs({
      type: "snapshot:created",
      snapshot: doc.toObject(),
      totalSnapshots,
      lastSavedAt: doc.recordedAt,
    });
    res.status(201).json({ ok: true, id: doc._id, recordedAt: doc.recordedAt });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to save snapshot" });
  }
});

// Query chronological timeline snapshots for website graphs
app.get("/api/game-snapshots", async (req, res) => {
  if (!requireDb(res)) return;
  try {
    const range = String(req.query.range || "24h");
    const limit = Math.min(1000, Math.max(20, Number(req.query.limit) || 400));
    const cutoff = getRangeCutoff(range);
    const query = cutoff ? { recordedAt: { $gte: cutoff } } : {};

    const docs = await GameSnapshot.find(query).sort({ recordedAt: 1 }).lean();
    const totalInRange = docs.length;
    const snapshots = downsample(docs, limit);

    res.json({
      ok: true,
      range,
      totalInRange,
      returned: snapshots.length,
      snapshots,
    });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to load timeline" });
  }
});

// Clear stored history
app.delete("/api/game-snapshots", async (_req, res) => {
  if (!requireDb(res)) return;
  try {
    const result = await GameSnapshot.deleteMany({});
    lastSavedAt = null;
    broadcastWs({ type: "snapshots:cleared", deleted: result.deletedCount });
    res.json({ ok: true, deleted: result.deletedCount });
  } catch (err) {
    res.status(500).json({ ok: false, error: err.message || "Failed to clear snapshots" });
  }
});

// Optional server-side 30m ESP32 poller (runs if ESP32_URL is configured in .env)
async function pollEspAndSave() {
  if (!ESP32_URL || mongoose.connection.readyState !== 1) return;
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 3000);
  try {
    const resp = await fetch(`${ESP32_URL}/game/status`, { signal: controller.signal });
    if (!resp.ok) return;
    const data = await resp.json();
    const doc = await GameSnapshot.create({
      ...data,
      espUrl: ESP32_URL,
      source: "server",
      recordedAt: new Date(),
    });
    lastSavedAt = doc.recordedAt;
    const totalSnapshots = await GameSnapshot.countDocuments().catch(() => null);
    broadcastWs({
      type: "snapshot:created",
      snapshot: doc.toObject(),
      totalSnapshots,
      lastSavedAt: doc.recordedAt,
    });
    console.log(`[POLL] Saved snapshot (lvl=${data.level}, ep=${data.ep}, best=${data.best})`);
  } catch (err) {
    console.warn(`[POLL] Could not reach ESP32 (${ESP32_URL}): ${err.message}`);
  } finally {
    clearTimeout(timeout);
  }
}

connectMongo().then(() => {
  httpServer.listen(PORT, () => {
    console.log(`[API] Backend listening on http://localhost:${PORT} (WebSocket at /ws)`);
    if (ESP32_URL) {
      console.log(`[POLL] Auto-polling ${ESP32_URL}/game/status every 30m`);
      setInterval(pollEspAndSave, 30 * 60 * 1000);
    }
  });
});
