import { useMemo, useState } from "react"
import {
  Activity,
  Database,
  Download,
  RefreshCw,
  Save,
  Trash2,
  TrendingUp,
} from "lucide-react"
import { Badge } from "@/components/ui/badge"
import { Button } from "@/components/ui/button"
import { Card, CardContent, CardHeader, CardTitle } from "@/components/ui/card"
import { Input } from "@/components/ui/input"
import { Switch } from "@/components/ui/switch"
import { ApiTerminal } from "@/components/ApiTerminal"
import { DailyInsights } from "@/components/DailyInsights"

function fmtTime(iso, showDate = false) {
  if (!iso) return "--"
  const d = new Date(iso)
  if (Number.isNaN(d.getTime())) return "--"
  const t = d.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit", second: "2-digit" })
  if (!showDate) return t
  return `${d.toLocaleDateString([], { month: "short", day: "numeric" })} ${t}`
}

function fmtVal(v, digits = 1) {
  const n = Number(v)
  if (!Number.isFinite(n)) return "--"
  if (Number.isInteger(n) && digits <= 1) return n.toLocaleString()
  return n.toFixed(digits)
}

const CSV_FIELDS = [
  "recordedAt",
  "recordedAtIST",
  "date",
  "source",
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
]

function downloadSnapshotsCsv(rows, range) {
  if (!rows || rows.length === 0) return
  const esc = (v) => {
    const s = v === null || v === undefined ? "" : String(v)
    return s.includes(",") || s.includes('"') || s.includes("\n")
      ? `"${s.replace(/"/g, '""')}"`
      : s
  }
  const lines = [CSV_FIELDS.join(",")]
  for (const r of rows) {
    lines.push(CSV_FIELDS.map((k) => esc(r[k])).join(","))
  }
  const blob = new Blob([lines.join("\n") + "\n"], { type: "text/csv;charset=utf-8;" })
  const url = URL.createObjectURL(blob)
  const a = document.createElement("a")
  a.href = url
  a.download = `chronoloop-snapshots-${range}.csv`
  document.body.appendChild(a)
  a.click()
  a.remove()
  URL.revokeObjectURL(url)
}

function TimelineChart({ title, subtitle, accentBg = "bg-[#C4F041]", accentText = "text-[#111111]", data, liveData, series, range }) {
  const [hoverIdx, setHoverIdx] = useState(null)
  const [hiddenKeys, setHiddenKeys] = useState(() => new Set())

  const visibleSeries = useMemo(
    () => series.filter((s) => !hiddenKeys.has(s.key)),
    [series, hiddenKeys]
  )

  const toggleSeries = (key) => {
    setHiddenKeys((prev) => {
      const next = new Set(prev)
      if (next.has(key)) {
        next.delete(key)
      } else if (next.size < series.length - 1) {
        // Keep at least one line visible
        next.add(key)
      }
      return next
    })
  }

  const chartW = 620
  const chartH = 190
  const padL = 44
  const padR = 14
  const padT = 14
  const padB = 26
  const innerW = chartW - padL - padR
  const innerH = chartH - padT - padB

  const computed = useMemo(() => {
    if (!data || data.length === 0 || visibleSeries.length === 0) return null
    let minY = Infinity
    let maxY = -Infinity
    for (const pt of data) {
      for (const s of visibleSeries) {
        const val = Number(pt[s.key])
        if (!Number.isFinite(val)) continue
        if (val < minY) minY = val
        if (val > maxY) maxY = val
      }
    }
    if (!Number.isFinite(minY) || !Number.isFinite(maxY)) return null
    if (minY === maxY) {
      minY = minY === 0 ? 0 : minY * 0.9
      maxY = maxY === 0 ? 1 : maxY * 1.1
    } else {
      const span = maxY - minY
      minY = Math.max(minY >= 0 ? 0 : minY - span * 0.08, minY - span * 0.08)
      maxY = maxY + span * 0.1
    }
    const ySpan = Math.max(1e-6, maxY - minY)

    const getX = (i) =>
      data.length === 1 ? padL + innerW / 2 : padL + (i / (data.length - 1)) * innerW
    const getY = (val) => padT + innerH - ((val - minY) / ySpan) * innerH

    const paths = visibleSeries.map((s) => {
      let d = ""
      let started = false
      const pts = []
      data.forEach((row, i) => {
        const v = Number(row[s.key])
        if (!Number.isFinite(v)) {
          started = false
          return
        }
        const x = getX(i)
        const y = getY(v)
        pts.push({ x, y, v, i })
        d += started ? ` L ${x.toFixed(1)} ${y.toFixed(1)}` : `M ${x.toFixed(1)} ${y.toFixed(1)}`
        started = true
      })
      return { ...s, d, pts }
    })

    const yTicks = [0, 0.5, 1].map((f) => ({
      y: padT + innerH - f * innerH,
      val: minY + f * ySpan,
    }))

    return { paths, yTicks, getX, getY }
  }, [data, visibleSeries, innerW, innerH])

  const showDate = range === "7d" || range === "all"
  const activePoint = hoverIdx !== null && data[hoverIdx] ? data[hoverIdx] : null
  const latestSnapshot = data && data.length > 0 ? data[data.length - 1] : null
  const badgeSource = activePoint || liveData || latestSnapshot

  return (
    <Card className="overflow-hidden bg-white">
      <div className={`flex flex-wrap items-center justify-between gap-2 border-b border-black/10 px-4 py-3 ${accentBg} ${accentText}`}>
        <div>
          <h4 className="text-xs font-extrabold tracking-wide uppercase">{title}</h4>
          <p className="text-[11px] opacity-80">{subtitle}</p>
        </div>
        <div className="flex flex-wrap items-center gap-2">
          {series.map((s) => {
            const isHidden = hiddenKeys.has(s.key)
            return (
              <button
                key={s.key}
                type="button"
                onClick={() => toggleSeries(s.key)}
                className={`inline-flex cursor-pointer items-center gap-1 rounded-full border border-black/15 px-2 py-0.5 font-mono text-[10px] font-bold text-[#111111] tabular-nums transition-opacity ${
                  isHidden
                    ? "bg-white/45 opacity-50 line-through"
                    : activePoint
                    ? "bg-white ring-1 ring-black/25"
                    : "bg-white/85 hover:bg-white"
                }`}
                title={
                  isHidden
                    ? `Click to show ${s.label}`
                    : activePoint
                    ? `Hovered (${activePoint.recordedAtIST || fmtTime(activePoint.recordedAt, true)}) — click to hide`
                    : liveData
                    ? `Live ESP32 value — click to hide`
                    : latestSnapshot
                    ? `Latest snapshot (${latestSnapshot.recordedAtIST || fmtTime(latestSnapshot.recordedAt, true)}) — click to hide`
                    : `Click to toggle ${s.label}`
                }
              >
                <span className="size-2 shrink-0 rounded-full" style={{ backgroundColor: s.color }} />
                <span className="text-[#5C5C56]">{s.label}:</span>
                <span className="text-[#111111]">
                  {badgeSource ? fmtVal(badgeSource[s.key], s.digits ?? 2) : "--"}
                </span>
              </button>
            )
          })}
        </div>
      </div>

      <CardContent className="p-3.5">
        {!computed ? (
          <div className="flex h-[190px] items-center justify-center rounded-xl border border-dashed border-black/15 bg-[#F8F8F4] text-xs font-semibold text-[#5C5C56]">
            No MongoDB snapshots in this range yet.
          </div>
        ) : (
          <div className="relative">
            <svg
              viewBox={`0 0 ${chartW} ${chartH}`}
              className="h-auto w-full select-none overflow-visible"
              onMouseLeave={() => setHoverIdx(null)}
              onTouchStart={(e) => {
                if (!e.touches[0]) return
                const rect = e.currentTarget.getBoundingClientRect()
                const relX = ((e.touches[0].clientX - rect.left) / rect.width) * chartW
                const ratio = Math.max(0, Math.min(1, (relX - padL) / innerW))
                setHoverIdx(Math.round(ratio * (data.length - 1)))
              }}
              onTouchMove={(e) => {
                if (!e.touches[0]) return
                const rect = e.currentTarget.getBoundingClientRect()
                const relX = ((e.touches[0].clientX - rect.left) / rect.width) * chartW
                const ratio = Math.max(0, Math.min(1, (relX - padL) / innerW))
                setHoverIdx(Math.round(ratio * (data.length - 1)))
              }}
              onMouseMove={(e) => {
                const rect = e.currentTarget.getBoundingClientRect()
                const relX = ((e.clientX - rect.left) / rect.width) * chartW
                const ratio = Math.max(0, Math.min(1, (relX - padL) / innerW))
                const idx = Math.round(ratio * (data.length - 1))
                setHoverIdx(idx)
              }}
            >
              {/* Horizontal grid lines & Y axis labels */}
              {computed.yTicks.map((t, i) => (
                <g key={i}>
                  <line
                    x1={padL}
                    x2={chartW - padR}
                    y1={t.y}
                    y2={t.y}
                    stroke="rgba(17,17,17,0.09)"
                    strokeDasharray={i === 0 ? undefined : "4 4"}
                  />
                  <text
                    x={padL - 6}
                    y={t.y + 3.5}
                    textAnchor="end"
                    className="fill-[#5C5C56] font-mono text-[9.5px]"
                  >
                    {Math.abs(t.val) >= 1000
                      ? `${(t.val / 1000).toFixed(1)}k`
                      : Number.isInteger(t.val)
                      ? t.val
                      : t.val.toFixed(1)}
                  </text>
                </g>
              ))}

              {/* Lines */}
              {computed.paths.map((p) => (
                <g key={p.key}>
                  <path
                    d={p.d}
                    fill="none"
                    stroke={p.color}
                    strokeWidth="2.4"
                    strokeLinecap="round"
                    strokeLinejoin="round"
                  />
                  {p.pts.length <= 24 &&
                    p.pts.map((pt) => (
                      <circle
                        key={pt.i}
                        cx={pt.x}
                        cy={pt.y}
                        r="2.6"
                        fill={p.color}
                        stroke="#FFFFFF"
                        strokeWidth="1"
                      />
                    ))}
                </g>
              ))}

              {/* X Axis Start / Mid / End labels */}
              {data.length > 0 && (
                <>
                  <text
                    x={padL}
                    y={chartH - 6}
                    textAnchor="start"
                    className="fill-[#5C5C56] font-mono text-[9.5px]"
                  >
                    {fmtTime(data[0].recordedAt, showDate)}
                  </text>
                  {data.length > 2 && (
                    <text
                      x={padL + innerW / 2}
                      y={chartH - 6}
                      textAnchor="middle"
                      className="fill-[#5C5C56] font-mono text-[9.5px]"
                    >
                      {fmtTime(data[Math.floor(data.length / 2)].recordedAt, showDate)}
                    </text>
                  )}
                  <text
                    x={chartW - padR}
                    y={chartH - 6}
                    textAnchor="end"
                    className="fill-[#5C5C56] font-mono text-[9.5px]"
                  >
                    {fmtTime(data[data.length - 1].recordedAt, showDate)}
                  </text>
                </>
              )}

              {/* Hover crosshair */}
              {hoverIdx !== null && data[hoverIdx] && (
                <g>
                  <line
                    x1={computed.getX(hoverIdx)}
                    x2={computed.getX(hoverIdx)}
                    y1={padT}
                    y2={padT + innerH}
                    stroke="#111111"
                    strokeWidth="1"
                    strokeDasharray="3 3"
                    opacity="0.45"
                  />
                  {computed.paths.map((p) => {
                    const v = Number(data[hoverIdx][p.key])
                    if (!Number.isFinite(v)) return null
                    return (
                      <circle
                        key={p.key}
                        cx={computed.getX(hoverIdx)}
                        cy={computed.getY(v)}
                        r="4.2"
                        fill={p.color}
                        stroke="#111111"
                        strokeWidth="1.5"
                      />
                    )
                  })}
                </g>
              )}
            </svg>

            {/* Live Tooltip */}
            {activePoint && (
              <div className="mt-2 flex flex-wrap items-center justify-between gap-2 rounded-xl border border-black/12 bg-[#F8F8F4] px-3 py-1.5 font-mono text-[10px]">
                <span className="font-bold text-[#111111]">
                  {activePoint.recordedAtIST || fmtTime(activePoint.recordedAt, true)}
                </span>
                <div className="flex flex-wrap gap-3">
                  {visibleSeries.map((s) => (
                    <span key={s.key} className="inline-flex items-center gap-1 font-bold">
                      <span className="size-2 rounded-full" style={{ backgroundColor: s.color }} />
                      <span className="text-[#5C5C56]">{s.label}:</span>
                      <span className="text-[#111111]">{fmtVal(activePoint[s.key], s.digits ?? 2)}</span>
                    </span>
                  ))}
                </div>
              </div>
            )}
          </div>
        )}
      </CardContent>
    </Card>
  )
}

export function AnalyticsSection({
  backendUrl,
  onBackendUrlChange,
  backendHealth,
  wsLive,
  snapshots,
  totalInRange,
  range,
  onRangeChange,
  autoLogDb,
  onAutoLogDbChange,
  secondsToNextSave,
  isConnected,
  hasGameData,
  liveData,
  telemetryStatus,
  apiLogs,
  onClearApiLogs,
  backendClient,
  onSaveNow,
  onRefresh,
  onClearHistory,
  savingNow,
  loading,
}) {
  const [draftUrl, setDraftUrl] = useState(backendUrl)
  const [prevBackendUrl, setPrevBackendUrl] = useState(backendUrl)

  if (backendUrl !== prevBackendUrl) {
    setPrevBackendUrl(backendUrl)
    setDraftUrl(backendUrl)
  }

  const handleApplyUrl = (e) => {
    e.preventDefault()
    onBackendUrlChange(draftUrl)
  }

  const dbOnline = Boolean(backendHealth?.mongoConnected)
  const latestSnapshot = snapshots && snapshots.length > 0 ? snapshots[snapshots.length - 1] : null
  const kpiSource = liveData || latestSnapshot
  const totalDays = backendHealth?.totalDays ?? 0
  const totalSaved = backendHealth?.totalSnapshots ?? 0

  return (
    <section id="analytics" className="mx-auto max-w-6xl px-3 py-14 sm:px-6 sm:py-16 lg:py-24">
      <div className="mb-8 flex flex-col gap-3 md:flex-row md:items-end md:justify-between">
        <div>
          <p className="font-hand text-2xl sm:text-3xl font-bold text-[#4F8CFF]">
            mongodb timeline history
          </p>
          <h2 className="mt-1 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.02]">
            Every game metric,{" "}
            <span className="font-serif-italic font-normal">over time.</span>
          </h2>
        </div>
        <div className="flex flex-wrap items-center gap-2">
          <Badge variant={dbOnline ? "lime" : "outline"} className="px-3 py-1">
            <Database className="size-3" />
            {dbOnline
              ? "MongoDB Connected"
              : backendHealth?.ok
              ? "Add MONGODB_URI in server/.env"
              : "Backend Offline"}
          </Badge>
          <Badge variant={wsLive ? "lime" : "outline"} className="font-mono text-[10px] px-3 py-1">
            <span
              className={`size-1.5 rounded-full ${wsLive ? "bg-[#111111]" : "bg-[#FF7A2F]"}`}
              style={wsLive ? { animation: "pulse-dot 1.4s ease-in-out infinite" } : undefined}
            />
            {wsLive ? "WS LIVE" : "WS RECONNECTING"}
          </Badge>
          {dbOnline && (
            <Badge variant="outline" className="font-mono text-[10px] px-3 py-1 tabular-nums">
              {totalDays} {totalDays === 1 ? "day" : "days"} • {totalSaved.toLocaleString()} saved
            </Badge>
          )}
        </div>
      </div>

      {/* Control Strip */}
      <Card className="mb-6 bg-[#EFEFEA]">
        <CardHeader className="pb-3">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <CardTitle className="flex items-center gap-2 text-base">
                <TrendingUp className="size-4" /> Auto-Log Every 15 Minutes
              </CardTitle>
            </div>
            <div className="flex flex-wrap items-center gap-2">
              <div className="flex items-center gap-2 rounded-full border border-black/12 bg-white px-3 py-1.5 text-xs font-bold">
                <span>Auto-post 15m</span>
                <Switch checked={autoLogDb} onCheckedChange={onAutoLogDbChange} />
              </div>
              {autoLogDb && isConnected && hasGameData && dbOnline && (
                <Badge variant="lime" className="font-mono text-[10px] px-3 py-1">
                  Next PUT in {String(Math.floor(secondsToNextSave / 60)).padStart(2, "0")}:
                  {String(secondsToNextSave % 60).padStart(2, "0")}
                </Badge>
              )}
            </div>
          </div>
        </CardHeader>

        <CardContent className="flex flex-col gap-3">
          <div className="flex flex-wrap items-center gap-2">
            <form onSubmit={handleApplyUrl} className="flex w-full min-w-0 gap-2 sm:min-w-[240px] sm:flex-1">
              <Input
                value={draftUrl}
                onChange={(e) => setDraftUrl(e.target.value)}
                placeholder="https://ntp-clock-2-0.onrender.com"
                className="h-9 bg-white font-mono text-xs"
              />
              <Button
                type="submit"
                variant="outline"
                className="h-9 rounded-xl border-black/15 bg-white px-3.5 text-xs font-bold"
              >
                Set API
              </Button>
            </form>

            <Button
              disabled={!dbOnline || !isConnected || !hasGameData || savingNow}
              onClick={onSaveNow}
              className="h-9 rounded-xl border border-black/15 bg-[#C4F041] px-4 text-xs font-extrabold text-[#111111] hover:bg-[#B4E22E]"
            >
              <Save className="size-3.5" /> {savingNow ? "Saving..." : "Save Snapshot"}
            </Button>

            <Button
              variant="outline"
              disabled={loading}
              onClick={onRefresh}
              className="h-9 rounded-xl border-black/15 bg-white px-3.5 text-xs font-bold"
            >
              <RefreshCw className={`size-3.5 ${loading ? "animate-spin" : ""}`} /> Refresh
            </Button>

            <Button
              variant="outline"
              disabled={snapshots.length === 0}
              onClick={() => downloadSnapshotsCsv(snapshots, range)}
              className="h-9 rounded-xl border-black/15 bg-white px-3 text-xs font-bold"
              title="Export visible timeline as CSV"
            >
              <Download className="size-3.5" /> CSV
            </Button>

            <Button
              variant="outline"
              disabled={!dbOnline || (backendHealth?.totalSnapshots || 0) === 0}
              onClick={() => {
                if (window.confirm("Delete all stored game snapshots from MongoDB?")) {
                  onClearHistory()
                }
              }}
              className="h-9 rounded-xl border-black/15 bg-white px-3 text-xs font-bold text-[#B0262A] hover:bg-[#E5484D]/10"
              title="Clear history"
            >
              <Trash2 className="size-3.5" />
            </Button>
          </div>

          <div className="flex flex-wrap items-center justify-between gap-2 pt-1">
            <div className="flex flex-wrap items-center gap-1 rounded-full border border-black/12 bg-white p-1">
              {[
                { id: "1h", label: "1H" },
                { id: "6h", label: "6H" },
                { id: "24h", label: "24H" },
                { id: "7d", label: "7D" },
                { id: "all", label: "ALL" },
              ].map((opt) => (
                <button
                  key={opt.id}
                  type="button"
                  onClick={() => onRangeChange(opt.id)}
                  className={`rounded-full px-3 py-1 font-mono text-[11px] font-bold transition-colors ${
                    range === opt.id
                      ? "bg-[#111111] text-[#C4F041]"
                      : "text-[#5C5C56] hover:text-[#111111]"
                  }`}
                >
                  {opt.label}
                </button>
              ))}
            </div>

            <div className="flex flex-wrap items-center gap-3 font-mono text-[11px] text-[#5C5C56]">
              <span className="inline-flex items-center gap-1">
                <Activity className="size-3.5 text-[#111111]" />
                Showing <b className="text-[#111111]">{snapshots.length}</b> / {totalInRange} pts
              </span>
              <span>
                Last saved:{" "}
                <b className="text-[#111111]">
                  {backendHealth?.lastSavedAt ? fmtTime(backendHealth.lastSavedAt, true) : "--"}
                </b>
              </span>
            </div>
          </div>

          {!dbOnline && backendHealth?.mongoError && (
            <div className="rounded-xl border border-[#FF7A2F]/40 bg-[#FFF1A8] px-3.5 py-2 text-[11px] font-semibold text-[#111111]">
              {backendHealth.mongoError}
            </div>
          )}

          {isConnected && telemetryStatus && (
            <div className="flex flex-wrap items-center gap-2 rounded-xl border border-black/12 bg-white px-3 py-2 font-mono text-[11px]">
              <Badge
                variant={
                  telemetryStatus.lastHttpCode >= 200 && telemetryStatus.lastHttpCode < 300
                    ? "lime"
                    : "outline"
                }
                className="text-[10px]"
              >
                ESP32 PUT: {telemetryStatus.lastHttpCode || "--"} {telemetryStatus.lastStatus || ""}
              </Badge>
              <span className="text-[#5C5C56]">
                Mode: <b className="text-[#111111]">{telemetryStatus.mode || "auto"}</b>
              </span>
              {typeof telemetryStatus.cooldownLeftSec === "number" && (
                <span className="text-[#5C5C56] tabular-nums">
                  Cooldown: <b className="text-[#111111]">{telemetryStatus.cooldownLeftSec}s</b>
                </span>
              )}
              {Array.isArray(telemetryStatus.currWR) && (
                <span className="text-[#5C5C56] tabular-nums">
                  WR:{" "}
                  <b className="text-[#111111]">{telemetryStatus.currWR.join("/")}%</b>
                </span>
              )}
              {telemetryStatus.pendingChange && (
                <Badge variant="orange" className="text-[10px]">
                  Pending sync
                </Badge>
              )}
              {telemetryStatus.failCount > 0 && (
                <span className="font-bold text-[#B0262A]">
                  Fails: {telemetryStatus.failCount}
                </span>
              )}
            </div>
          )}
        </CardContent>
      </Card>

      {/* Summary KPI Strip */}
      <div className="mb-4 grid grid-cols-2 gap-3 sm:grid-cols-3 lg:grid-cols-6">
        {[
          { label: "Best Score", val: fmtVal(kpiSource?.best, 0), bg: "bg-[#C4F041]" },
          { label: "Level", val: fmtVal(kpiSource?.level, 0), bg: "bg-white" },
          { label: "Overall WR", val: kpiSource ? `${fmtVal(kpiSource.winRate, 0)}%` : "--", bg: "bg-[#4F8CFF] text-white" },
          { label: "Episodes", val: fmtVal(kpiSource?.ep, 0), bg: "bg-[#FFF1A8]" },
          { label: "Avg Reward", val: fmtVal(kpiSource?.avgR, 1), bg: "bg-[#9DB89A]" },
          {
            label: liveData ? "Source" : "Saved Entries",
            val: liveData ? "LIVE ESP32" : totalSaved.toLocaleString(),
            bg: "bg-[#EFEFEA]",
          },
        ].map((k) => (
          <div
            key={k.label}
            className={`rounded-2xl border border-black/12 px-3.5 py-2.5 ${k.bg}`}
          >
            <p className="text-[10px] font-bold uppercase tracking-wider opacity-75">{k.label}</p>
            <p className="mt-0.5 font-mono text-lg font-extrabold tabular-nums">{k.val}</p>
          </div>
        ))}
      </div>

      <p className="mb-3 text-[11px] font-medium text-[#5C5C56]">
        Tip: Click any badge inside a chart header to hide/show that line and auto-zoom the Y-axis.
      </p>

      {/* 6 Comprehensive Real-Time Timeline Charts */}
      <div className="grid gap-4 lg:grid-cols-2">
        <TimelineChart
          title="Score, Best & Level"
          subtitle="Progression across game runs"
          accentBg="bg-[#C4F041]"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "best", label: "Best", color: "#111111", digits: 0 },
            { key: "level", label: "Level", color: "#4F8CFF", digits: 0 },
            { key: "totalRun", label: "Run Total", color: "#FF7A2F", digits: 0 },
            { key: "score", label: "Round", color: "#16A34A", digits: 0 },
          ]}
        />

        <TimelineChart
          title="Win Rates (Overall / 1B / 2B / 3B)"
          subtitle="Success percentage by ball count"
          accentBg="bg-[#4F8CFF]"
          accentText="text-white"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "winRate", label: "Overall %", color: "#111111", digits: 0 },
            { key: "wr1B", label: "1B %", color: "#16A34A", digits: 0 },
            { key: "wr2B", label: "2B %", color: "#4F8CFF", digits: 0 },
            { key: "wr3B", label: "3B %", color: "#E11D48", digits: 0 },
          ]}
        />

        <TimelineChart
          title="Rewards & Fitness"
          subtitle="Average reward, last episode & meta fitness"
          accentBg="bg-[#9DB89A]"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "fitness", label: "Fitness", color: "#D97706", digits: 1 },
            { key: "avgR", label: "Avg R", color: "#111111", digits: 1 },
            { key: "lastEpR", label: "Last Ep R", color: "#4F8CFF", digits: 1 },
          ]}
        />

        <TimelineChart
          title="Agent 1 • Neural Learning"
          subtitle="Maturity %, replay coverage %, TD loss & epsilon"
          accentBg="bg-[#FFF1A8]"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "knowledge", label: "Maturity %", color: "#111111", digits: 0 },
            { key: "coverage", label: "Replay %", color: "#4F8CFF", digits: 0 },
            { key: "uniformity", label: "Actions %", color: "#16A34A", digits: 0 },
          ]}
        />

        <TimelineChart
          title="Speed Controller & Multipliers"
          subtitle="Game speed, tray gear, max speed & best 3-ball"
          accentBg="bg-[#FF7A2F]"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "speed", label: "Speed ×", color: "#111111", digits: 2 },
            { key: "trayGear", label: "Gear ×", color: "#16A34A", digits: 2 },
            { key: "maxSpeed", label: "Max ×", color: "#D97706", digits: 2 },
            { key: "best3Spd", label: "Best 3B ×", color: "#E11D48", digits: 2 },
          ]}
        />

        <TimelineChart
          title="Epsilon (ε) Decay & TD Loss"
          subtitle="Exploration across all 3 agents + neural net loss"
          accentBg="bg-[#EFEFEA]"
          data={snapshots}
          liveData={liveData}
          range={range}
          series={[
            { key: "eps", label: "A1 ε", color: "#4F8CFF", digits: 3 },
            { key: "metaEps", label: "A2 ε", color: "#9333EA", digits: 3 },
            { key: "spdEps", label: "A3 ε", color: "#16A34A", digits: 3 },
            { key: "nnLoss", label: "TD Loss", color: "#E11D48", digits: 2 },
          ]}
        />
      </div>

      {/* Daily Breakdown Table / Calendar + Side-by-Side Two-Day Compare */}
      <DailyInsights
        backendClient={backendClient}
        snapshots={snapshots}
        dbOnline={dbOnline}
      />

      {/* Live API Call Terminal (ESP32 LAN + Backend / MongoDB) */}
      <ApiTerminal
        logs={apiLogs}
        onClear={onClearApiLogs}
        wsLive={wsLive}
        isConnected={isConnected}
      />
    </section>
  )
}
