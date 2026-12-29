// ESP32 NTP Clock 2.0 Wi-Fi API Client
// Matches HTTP endpoints exposed in NTP_clock_2.0.ino

const STORAGE_KEY = "chronoloop_esp32_url";
const CALENDARIFIC_KEY = "chronoloop_calendarific_key";
const BACKEND_URL_KEY = "chronoloop_backend_url";

export function loadBackendUrl() {
  try {
    return localStorage.getItem(BACKEND_URL_KEY) || "https://ntp-clock-2-0.onrender.com";
  } catch {
    return "https://ntp-clock-2-0.onrender.com";
  }
}

export function saveBackendUrl(url) {
  try {
    const clean = normalizeBaseUrl(url);
    if (clean) localStorage.setItem(BACKEND_URL_KEY, clean);
  } catch {
    // ignore storage errors
  }
}

const DYNAMIC_SNAPSHOT_FIELDS = [
  "best", "level", "totalRun", "score",
  "winRate", "wr1B", "wr2B", "wr3B",
  "fitness", "avgR", "lastEpR",
  "knowledge", "coverage", "uniformity",
  "speed", "trayGear", "maxSpeed", "best3Spd",
  "eps", "metaEps", "spdEps", "nnLoss",
  "ep",
];

function pickDynamicSnapshot(data) {
  const out = {};
  for (const key of DYNAMIC_SNAPSHOT_FIELDS) {
    const val = Number(data?.[key]);
    if (Number.isFinite(val)) out[key] = val;
  }
  return out;
}

export function createBackendClient(baseUrl) {
  const base = normalizeBaseUrl(baseUrl) || "https://ntp-clock-2-0.onrender.com";
  return {
    base,
    getHealth: async () => {
      const res = await fetchWithTimeout(`${base}/api/health`, {}, 15000);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    getSnapshots: async (range = "24h", limit = 400) => {
      const res = await fetchWithTimeout(
        `${base}/api/game-snapshots?range=${encodeURIComponent(range)}&limit=${limit}`,
        {},
        15000
      );
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    getDays: async () => {
      const res = await fetchWithTimeout(`${base}/api/days`, {}, 15000);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    getDayEntries: async (dateKey) => {
      const res = await fetchWithTimeout(
        `${base}/api/days/${encodeURIComponent(dateKey)}`,
        {},
        15000
      );
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    putSnapshot: async (data, espUrl) => {
      const res = await fetchWithTimeout(
        `${base}/api/game-snapshots`,
        {
          method: "PUT",
          headers: { "Content-Type": "application/json" },
          body: JSON.stringify({ espUrl, source: "browser", data: pickDynamicSnapshot(data) }),
        },
        20000
      );
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    getLogs: async () => {
      const res = await fetchWithTimeout(`${base}/api/logs`, {}, 10000);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    clearLogs: async () => {
      const res = await fetchWithTimeout(`${base}/api/logs`, { method: "DELETE" }, 10000);
      if (!res.ok) throw new Error(`HTTP ${res.status}`);
      return res.json();
    },
    clearSnapshots: async (password) => {
      const res = await fetchWithTimeout(
        `${base}/api/game-snapshots`,
        {
          method: "DELETE",
          headers: {
            "x-delete-password": String(password || ""),
          },
        },
        15000
      );
      if (!res.ok) {
        let msg = `HTTP ${res.status}`;
        try {
          const errBody = await res.json();
          if (errBody?.error) msg = errBody.error;
        } catch {
          // ignore non-JSON error body
        }
        const err = new Error(msg);
        err.status = res.status;
        throw err;
      }
      return res.json();
    },
  };
}

export function loadCalendarificKey() {
  try {
    return localStorage.getItem(CALENDARIFIC_KEY) || "";
  } catch {
    return "";
  }
}

export function saveCalendarificKey(key) {
  try {
    const clean = (key || "").trim();
    if (clean) localStorage.setItem(CALENDARIFIC_KEY, clean);
    else localStorage.removeItem(CALENDARIFIC_KEY);
  } catch {
    // ignore storage errors
  }
}

export function eventsToCsv(list, headerLine = "") {
  const lines = [];
  if (headerLine) lines.push(headerLine);
  for (const ev of list) {
    const d = Math.max(1, Math.min(31, Number(ev.day) || 0));
    const m = Math.max(1, Math.min(12, Number(ev.month) || 0));
    const cleanName = String(ev.name || "")
      .replace(/[\r\n]+/g, " ")
      .replace(/,/g, " ")
      .trim();
    if (d && m && cleanName) lines.push(`${d},${m},${cleanName}`);
  }
  return lines.join("\n") + (lines.length ? "\n" : "");
}

export async function fetchIndiaHolidays({ apiKey, year, includeAll = false }) {
  const key = (apiKey || "").trim();
  if (!key) throw new Error("Enter your free Calendarific API key first.");
  const yr = Number(year) || new Date().getFullYear();
  const typeParam = includeAll ? "" : "&type=national,religious";
  const url = `https://calendarific.com/api/v2/holidays?api_key=${encodeURIComponent(
    key
  )}&country=IN&year=${yr}${typeParam}`;
  const res = await fetchWithTimeout(url, {}, 8000);
  if (!res.ok) {
    throw new Error(`Calendarific responded HTTP ${res.status}`);
  }
  const data = await res.json();
  const raw = data?.response?.holidays || [];
  if (!Array.isArray(raw)) {
    throw new Error(data?.meta?.error_detail || "Unexpected Calendarific response.");
  }

  // Deduplicate same day+month+name
  const seen = new Set();
  const out = [];
  for (const h of raw) {
    const dt = h?.date?.datetime;
    if (!dt?.day || !dt?.month || !h?.name) continue;
    const keyStr = `${dt.day}-${dt.month}-${h.name.toLowerCase()}`;
    if (seen.has(keyStr)) continue;
    seen.add(keyStr);
    out.push({ day: dt.day, month: dt.month, name: h.name });
  }
  out.sort((a, b) => a.month - b.month || a.day - b.day);
  return { year: yr, holidays: out };
}

export function normalizeBaseUrl(raw) {
  const trimmed = (raw || "").trim().replace(/\/+$/, "");
  if (!trimmed) return "";
  if (/^https?:\/\//i.test(trimmed)) return trimmed;
  return `http://${trimmed}`;
}

export function loadSavedEspUrl() {
  try {
    return localStorage.getItem(STORAGE_KEY) || "";
  } catch {
    return "";
  }
}

export function saveEspUrl(url) {
  try {
    const clean = normalizeBaseUrl(url);
    if (clean) localStorage.setItem(STORAGE_KEY, clean);
  } catch {
    // ignore storage errors
  }
}

export function clearSavedEspUrl() {
  try {
    localStorage.removeItem(STORAGE_KEY);
  } catch {
    // ignore storage errors
  }
}

const apiLogListeners = new Set();
const recentClientLogs = [];
let nextClientLogId = 1;

function formatIstMs(dateObj = new Date()) {
  const ist = new Date(dateObj.getTime() + 5.5 * 60 * 60 * 1000);
  return `${ist.toISOString().slice(11, 23)} IST`;
}

function emitApiLog(entry) {
  recentClientLogs.push(entry);
  if (recentClientLogs.length > 200) recentClientLogs.shift();
  for (const fn of apiLogListeners) {
    try {
      fn(entry);
    } catch {
      // ignore listener errors
    }
  }
}

export function subscribeApiLogs(listener) {
  apiLogListeners.add(listener);
  return () => apiLogListeners.delete(listener);
}

export function clearClientApiLogs() {
  recentClientLogs.length = 0;
}

async function fetchWithTimeout(url, options = {}, timeoutMs = 2800) {
  const controller = new AbortController();
  const id = setTimeout(() => controller.abort(), timeoutMs);
  try {
    const res = await fetch(url, { ...options, signal: controller.signal });
    return res;
  } finally {
    clearTimeout(id);
  }
}

function isPrivateLanHost(baseUrl) {
  try {
    const u = new URL(baseUrl);
    if (u.protocol !== "http:") return false;
    const h = u.hostname;
    if (h.endsWith(".local")) return true;
    if (/^192\.168\.\d+\.\d+$/.test(h)) return true;
    if (/^10\.\d+\.\d+\.\d+$/.test(h)) return true;
    if (/^172\.(1[6-9]|2\d|3[0-1])\.\d+\.\d+$/.test(h)) return true;
    return false;
  } catch {
    return false;
  }
}

async function loggedEspFetch(base, path, options = {}, timeoutMs = 2800) {
  const method = (options.method || "GET").toUpperCase();
  const startedAt = new Date();
  const t0 = typeof performance !== "undefined" ? performance.now() : Date.now();
  const fullUrl = `${base}${path}`;
  // Tell Chrome's Local Network Access that private LAN HTTP requests are intentional
  const fetchOptions = isPrivateLanHost(base)
    ? { ...options, targetAddressSpace: "local" }
    : options;

  try {
    const res = await fetchWithTimeout(fullUrl, fetchOptions, timeoutMs);
    const durationMs = Math.max(
      0,
      Math.round((typeof performance !== "undefined" ? performance.now() : Date.now()) - t0)
    );
    const opaque = res.type === "opaque";
    emitApiLog({
      id: `esp-${startedAt.getTime()}-${nextClientLogId++}`,
      ts: startedAt.toISOString(),
      tsIST: formatIstMs(startedAt),
      channel: "ESP32",
      caller: "browser->esp32",
      method,
      path,
      status: opaque ? "OPAQUE" : res.status,
      durationMs,
      ok: opaque || res.ok,
      bytes: Number(res.headers?.get?.("content-length")) || null,
    });
    return res;
  } catch (err) {
    const durationMs = Math.max(
      0,
      Math.round((typeof performance !== "undefined" ? performance.now() : Date.now()) - t0)
    );
    emitApiLog({
      id: `esp-${startedAt.getTime()}-${nextClientLogId++}`,
      ts: startedAt.toISOString(),
      tsIST: formatIstMs(startedAt),
      channel: "ESP32",
      caller: "browser->esp32",
      method,
      path,
      status: "ERR",
      durationMs,
      ok: false,
      error: err?.name === "AbortError" ? `timeout (${timeoutMs}ms)` : err?.message || "failed",
    });
    throw err;
  }
}

export function createEspClient(baseUrl) {
  const base = normalizeBaseUrl(baseUrl);

  async function getJson(path, timeoutMs = 2800) {
    if (!base) throw new Error("No ESP32 IP configured");
    const res = await loggedEspFetch(base, path, {}, timeoutMs);
    if (!res.ok) {
      const err = new Error(`ESP32 responded ${res.status} for ${path}`);
      err.status = res.status;
      throw err;
    }
    return res.json();
  }

  async function sendAction(path, allowNoCorsFallback = false) {
    if (!base) throw new Error("No ESP32 IP configured");
    try {
      const res = await loggedEspFetch(base, path, {
        method: "GET",
      });
      return { ok: res.ok, opaque: false };
    } catch (err) {
      if (allowNoCorsFallback && err.name !== "AbortError") {
        await loggedEspFetch(base, path, {
          method: "GET",
          mode: "no-cors",
        });
        return { ok: true, opaque: true };
      }
      throw err;
    }
  }

  return {
    base,
    getSysStatus: () => getJson("/sys/status"),
    getTelemetryStatus: () => getJson("/telemetry/status"),
    getSettings: () => getJson("/settings"),
    getEvents: () => getJson("/events"),
    saveHolidaysCsv: async (csvText) => {
      if (!base) throw new Error("No ESP32 IP configured");
      const res = await loggedEspFetch(base, "/holidays", {
        method: "POST",
        headers: { "Content-Type": "text/plain" },
        body: csvText,
      }, 6000);
      if (!res.ok) throw new Error(`ESP32 responded ${res.status} for /holidays`);
      return res.json();
    },
    saveBirthdaysCsv: async (csvText) => {
      if (!base) throw new Error("No ESP32 IP configured");
      const res = await loggedEspFetch(base, "/birthdays", {
        method: "POST",
        headers: { "Content-Type": "text/plain" },
        body: csvText,
      }, 6000);
      if (!res.ok) throw new Error(`ESP32 responded ${res.status} for /birthdays`);
      return res.json();
    },
    getStopwatchStatus: () => getJson("/stopwatch/status"),
    getGameStatus: () => getJson("/game/status"),

    stopwatchAction: (action, show) => {
      const q =
        action === "toggle_show"
          ? `/stopwatch?action=toggle_show&show=${show ? 1 : 0}`
          : `/stopwatch?action=${encodeURIComponent(action)}`;
      return sendAction(q, true);
    },

    bucketsAction: ({ show, action, side } = {}) => {
      const params = new URLSearchParams();
      if (typeof show === "boolean") params.set("show", show ? "1" : "0");
      if (action) params.set("action", action);
      if (side) params.set("side", side);
      return getJson(`/buckets?${params.toString()}`);
    },

    gameAction: ({ mode, action, train, resetAi } = {}) => {
      const params = new URLSearchParams();
      if (typeof mode === "boolean") params.set("mode", mode ? "1" : "0");
      if (action) params.set("action", action);
      if (typeof train === "number") params.set("train", String(train));
      if (resetAi) params.set("reset_ai", "1");
      return getJson(`/game?${params.toString()}`);
    },

    gameConfig: ({ gravity, baseSpeed, paddleSpeed, reset } = {}) => {
      const params = new URLSearchParams();
      if (reset) {
        params.set("reset", "1");
      } else {
        if (typeof gravity === "number") params.set("gravity", gravity.toFixed(2));
        if (typeof baseSpeed === "number") params.set("baseSpeed", baseSpeed.toFixed(1));
        if (typeof paddleSpeed === "number") params.set("paddleSpeed", paddleSpeed.toFixed(1));
      }
      return getJson(`/game/config?${params.toString()}`);
    },

    saveDisplay: async (settings) => {
      const params = new URLSearchParams({ save_display: "1", json: "1" });
      if (settings.displayPower) params.set("power", "on");
      if (settings.show12h) params.set("12h", "on");
      if (settings.show24h) params.set("24h", "on");
      if (settings.showDate) params.set("date", "on");
      if (settings.showWeather) params.set("weather", "on");
      if (settings.showHoliday) params.set("holiday", "on");
      if (settings.showBuckets) params.set("buckets", "on");
      return getJson(`/update?${params.toString()}`, 4500);
    },

    saveAdvanced: async (settings) => {
      const params = new URLSearchParams({ save_advanced: "1", json: "1" });
      if (settings.showCustomText) params.set("show_custom", "on");
      params.set("custom_text", (settings.customText || "").slice(0, 60));
      if (settings.autoBrightness) params.set("auto_bright", "on");
      params.set("brightness", String(Math.max(0, Math.min(15, Number(settings.manualBrightness) || 0))));
      if (settings.enableDeepSleep) params.set("deep_sleep", "on");
      params.set("ds_start", String(Math.max(0, Math.min(23, Number(settings.deepSleepStart) || 0))));
      params.set("ds_end", String(Math.max(0, Math.min(23, Number(settings.deepSleepEnd) || 0))));
      return getJson(`/update?${params.toString()}`, 4500);
    },

    sleep: async (paramsObj) => {
      if (!base) throw new Error("No ESP32 IP configured");
      const params = new URLSearchParams();
      if (paramsObj.untilMorning) params.set("until_morning", "1");
      else if (paramsObj.hours) params.set("hours", String(paramsObj.hours));
      else if (paramsObj.minutes) params.set("minutes", String(paramsObj.minutes));
      const res = await loggedEspFetch(base, `/sleep?${params.toString()}`, {}, 4500);
      if (!res.ok) throw new Error(`ESP32 responded ${res.status} for /sleep`);
      return res.text();
    },
  };
}

export const DEFAULT_DISPLAY_SETTINGS = {
  displayPower: false,
  show12h: false,
  show24h: false,
  showDate: false,
  showWeather: false,
  showHoliday: false,
  showBuckets: false,
  autoBrightness: false,
  manualBrightness: 0,
  showCustomText: false,
  customText: "",
  enableDeepSleep: false,
  deepSleepStart: 3,
  deepSleepEnd: 7,
};

export function formatBytes(bytes) {
  if (bytes === null || bytes === undefined || !Number.isFinite(Number(bytes))) {
    return "--";
  }
  const b = Number(bytes);
  if (b < 1024) return `${b} B`;
  if (b < 1024 * 1024) return `${(b / 1024).toFixed(1)} KB`;
  return `${(b / (1024 * 1024)).toFixed(2)} MB`;
}
