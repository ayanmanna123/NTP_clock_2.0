import mongoose from "mongoose";

// Dynamic fields only — the 22 metrics plotted across the 6 charts + episode counter
export const DYNAMIC_SNAPSHOT_FIELDS = [
  "best",
  "level",
  "totalRun",
  "score",
  "winRate",
  "wr1B",
  "wr2B",
  "wr3B",
  "fitness",
  "avgR",
  "lastEpR",
  "knowledge",
  "coverage",
  "uniformity",
  "speed",
  "trayGear",
  "maxSpeed",
  "best3Spd",
  "eps",
  "metaEps",
  "spdEps",
  "nnLoss",
  "ep",
];

const snapshotEntrySchema = new mongoose.Schema(
  {
    recordedAt: { type: Date, default: Date.now, required: true },
    recordedAtIST: { type: String, default: "" },
    source: { type: String, enum: ["browser", "server", "esp32"], default: "esp32" },

    // Score, Best & Level
    best: Number,
    level: Number,
    totalRun: Number,
    score: Number,

    // Win Rates
    winRate: Number,
    wr1B: Number,
    wr2B: Number,
    wr3B: Number,

    // Rewards & Fitness
    fitness: Number,
    avgR: Number,
    lastEpR: Number,

    // Agent 1 Neural Learning
    knowledge: Number,
    coverage: Number,
    uniformity: Number,

    // Speed Controller & Multipliers
    speed: Number,
    trayGear: Number,
    maxSpeed: Number,
    best3Spd: Number,

    // Epsilon Decay & TD Loss + Episode Count
    eps: Number,
    metaEps: Number,
    spdEps: Number,
    nnLoss: Number,
    ep: Number,
  },
  {
    _id: true,
    versionKey: false,
  }
);

// One MongoDB document per IST (UTC+5:30) day — entries are appended via PUT ($push + upsert)
const dailyGameSnapshotSchema = new mongoose.Schema(
  {
    date: { type: String, required: true, unique: true, index: true }, // "YYYY-MM-DD" in IST
    espUrl: { type: String, default: "" },
    updatedAt: { type: Date, default: Date.now },
    updatedAtIST: { type: String, default: "" },
    entries: { type: [snapshotEntrySchema], default: [] },
  },
  {
    collection: "gamesnapshots",
    versionKey: false,
    autoIndex: false, // Index is synced in connectMongo() after legacy docs are deleted
  }
);

export const GameSnapshot = mongoose.model("GameSnapshot", dailyGameSnapshotSchema);
