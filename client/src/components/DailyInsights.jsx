import { useEffect, useMemo, useState } from "react"
import { CalendarDays, ChevronLeft, ChevronRight, GitCompareArrows, Table2 } from "lucide-react"
import { Badge } from "@/components/ui/badge"
import { Card, CardContent, CardHeader, CardTitle } from "@/components/ui/card"

const IST_OFFSET_MS = 5.5 * 60 * 60 * 1000

function getIstMinuteOfDay(iso) {
  if (!iso) return null
  const d = new Date(iso)
  if (Number.isNaN(d.getTime())) return null
  const ist = new Date(d.getTime() + IST_OFFSET_MS)
  return ist.getUTCHours() * 60 + ist.getUTCMinutes() + ist.getUTCSeconds() / 60
}

function fmtMinute(min) {
  const m = Math.max(0, Math.min(1439, Math.round(min)))
  const hh = String(Math.floor(m / 60)).padStart(2, "0")
  const mm = String(m % 60).padStart(2, "0")
  return `${hh}:${mm}`
}

function fmtNum(v, digits = 0) {
  const n = Number(v)
  if (!Number.isFinite(n)) return "--"
  if (Number.isInteger(n) && digits <= 1) return n.toLocaleString()
  return n.toFixed(digits)
}

function buildFallbackSummaries(snapshots = []) {
  const byDay = new Map()
  for (const s of snapshots) {
    const key =
      s.date ||
      (s.recordedAt
        ? new Date(new Date(s.recordedAt).getTime() + IST_OFFSET_MS).toISOString().slice(0, 10)
        : null)
    if (!key) continue
    if (!byDay.has(key)) byDay.set(key, [])
    byDay.get(key).push(s)
  }

  return Array.from(byDay.entries())
    .sort((a, b) => (a[0] < b[0] ? 1 : -1))
    .map(([date, entries]) => {
      let minWr = Infinity
      let maxWr = -Infinity
      let bestScore = -Infinity
      let maxLevel = -Infinity
      let sumAvgR = 0
      let countAvgR = 0
      for (const e of entries) {
        const wr = Number(e.winRate)
        if (Number.isFinite(wr)) {
          if (wr < minWr) minWr = wr
          if (wr > maxWr) maxWr = wr
        }
        const b = Number(e.best)
        if (Number.isFinite(b) && b > bestScore) bestScore = b
        const lv = Number(e.level)
        if (Number.isFinite(lv) && lv > maxLevel) maxLevel = lv
        const ar = Number(e.avgR)
        if (Number.isFinite(ar)) {
          sumAvgR += ar
          countAvgR++
        }
      }
      const last = entries[entries.length - 1]
      return {
        date,
        entryCount: entries.length,
        minWinRate: Number.isFinite(minWr) ? minWr : null,
        maxWinRate: Number.isFinite(maxWr) ? maxWr : null,
        lastWinRate: Number.isFinite(Number(last?.winRate)) ? Number(last.winRate) : null,
        bestScore: Number.isFinite(bestScore) ? bestScore : null,
        maxLevel: Number.isFinite(maxLevel) ? maxLevel : null,
        lastEpisodes: Number.isFinite(Number(last?.ep)) ? Number(last.ep) : null,
        avgReward: countAvgR > 0 ? Number((sumAvgR / countAvgR).toFixed(2)) : null,
        updatedAtIST: last?.recordedAtIST || "",
        entries,
      }
    })
}

const COMPARE_METRICS = [
  { key: "winRate", label: "Overall WR %", digits: 0 },
  { key: "wr1B", label: "1B WR %", digits: 0 },
  { key: "wr2B", label: "2B WR %", digits: 0 },
  { key: "wr3B", label: "3B WR %", digits: 0 },
  { key: "best", label: "Best Score", digits: 0 },
  { key: "level", label: "Level", digits: 0 },
  { key: "avgR", label: "Avg Reward", digits: 1 },
  { key: "fitness", label: "Fitness", digits: 1 },
  { key: "knowledge", label: "Maturity %", digits: 0 },
  { key: "speed", label: "Speed ×", digits: 2 },
  { key: "nnLoss", label: "TD Loss", digits: 2 },
]

function DayCompareChart({ entriesA, entriesB, labelA, labelB, metric }) {
  const [hoverMin, setHoverMin] = useState(null)

  const chartW = 680
  const chartH = 210
  const padL = 46
  const padR = 16
  const padT = 16
  const padB = 28
  const innerW = chartW - padL - padR
  const innerH = chartH - padT - padB

  const computed = useMemo(() => {
    const mapPoints = (arr) =>
      (arr || [])
        .map((e) => {
          const min = getIstMinuteOfDay(e.recordedAt)
          const val = Number(e[metric.key])
          if (min === null || !Number.isFinite(val)) return null
          return { min, val, recordedAtIST: e.recordedAtIST }
        })
        .filter(Boolean)
        .sort((a, b) => a.min - b.min)

    const ptsA = mapPoints(entriesA)
    const ptsB = mapPoints(entriesB)
    if (ptsA.length === 0 && ptsB.length === 0) return null

    let minY = Infinity
    let maxY = -Infinity
    for (const p of [...ptsA, ...ptsB]) {
      if (p.val < minY) minY = p.val
      if (p.val > maxY) maxY = p.val
    }
    if (minY === maxY) {
      minY = minY === 0 ? 0 : minY * 0.9
      maxY = maxY === 0 ? 1 : maxY * 1.1
    } else {
      const span = maxY - minY
      minY = Math.max(minY >= 0 ? 0 : minY - span * 0.08, minY - span * 0.08)
      maxY = maxY + span * 0.1
    }
    const ySpan = Math.max(1e-6, maxY - minY)

    const getX = (min) => padL + (min / 1440) * innerW
    const getY = (val) => padT + innerH - ((val - minY) / ySpan) * innerH

    const makePath = (pts) =>
      pts
        .map((p, i) => `${i === 0 ? "M" : "L"} ${getX(p.min).toFixed(1)} ${getY(p.val).toFixed(1)}`)
        .join(" ")

    const yTicks = [0, 0.5, 1].map((f) => ({
      y: padT + innerH - f * innerH,
      val: minY + f * ySpan,
    }))

    const xTicks = [0, 360, 720, 1080, 1440].map((m) => ({
      x: getX(m),
      label: m === 1440 ? "24:00" : fmtMinute(m),
    }))

    return {
      ptsA,
      ptsB,
      pathA: makePath(ptsA),
      pathB: makePath(ptsB),
      yTicks,
      xTicks,
      getX,
      getY,
      lastA: ptsA.length > 0 ? ptsA[ptsA.length - 1].val : null,
      lastB: ptsB.length > 0 ? ptsB[ptsB.length - 1].val : null,
    }
  }, [entriesA, entriesB, metric, innerW, innerH])

  const nearest = (pts, targetMin) => {
    if (!pts || pts.length === 0 || targetMin === null) return null
    let best = pts[0]
    let diff = Math.abs(pts[0].min - targetMin)
    for (const p of pts) {
      const d = Math.abs(p.min - targetMin)
      if (d < diff) {
        diff = d
        best = p
      }
    }
    return best
  }

  const hoverA = computed ? nearest(computed.ptsA, hoverMin) : null
  const hoverB = computed ? nearest(computed.ptsB, hoverMin) : null
  const delta =
    computed && computed.lastA !== null && computed.lastB !== null
      ? computed.lastA - computed.lastB
      : null

  return (
    <div className="rounded-xl border border-black/10 bg-[#FAF9F6] p-3">
      <div className="mb-2 flex flex-wrap items-center justify-between gap-2 text-[11px] font-mono">
        <div className="flex flex-wrap items-center gap-3">
          <span className="inline-flex items-center gap-1.5 font-bold text-[#111111]">
            <span className="size-2.5 rounded-full bg-[#111111]" />
            Day A: {labelA || "--"} ({computed?.lastA !== null && computed?.lastA !== undefined ? fmtNum(computed.lastA, metric.digits) : "--"})
          </span>
          <span className="inline-flex items-center gap-1.5 font-bold text-[#4F8CFF]">
            <span className="size-2.5 rounded-full bg-[#4F8CFF]" />
            Day B: {labelB || "--"} ({computed?.lastB !== null && computed?.lastB !== undefined ? fmtNum(computed.lastB, metric.digits) : "--"})
          </span>
        </div>
        {delta !== null && (
          <Badge variant={delta >= 0 ? "lime" : "outline"} className="font-mono text-[10px]">
            Δ A vs B: {delta >= 0 ? "+" : ""}
            {fmtNum(delta, metric.digits)}
          </Badge>
        )}
      </div>

      {!computed ? (
        <div className="flex h-[180px] items-center justify-center rounded-lg border border-dashed border-black/15 text-xs font-semibold text-[#5C5C56]">
          Select days with saved entries to compare side-by-side.
        </div>
      ) : (
        <>
          <svg
            viewBox={`0 0 ${chartW} ${chartH}`}
            className="h-auto w-full select-none overflow-visible"
            onMouseLeave={() => setHoverMin(null)}
            onMouseMove={(e) => {
              const rect = e.currentTarget.getBoundingClientRect()
              const relX = ((e.clientX - rect.left) / rect.width) * chartW
              const ratio = Math.max(0, Math.min(1, (relX - padL) / innerW))
              setHoverMin(ratio * 1440)
            }}
          >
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
                  {Math.abs(t.val) >= 1000 ? `${(t.val / 1000).toFixed(1)}k` : Number.isInteger(t.val) ? t.val : t.val.toFixed(1)}
                </text>
              </g>
            ))}

            {computed.xTicks.map((t, i) => (
              <text
                key={i}
                x={t.x}
                y={chartH - 6}
                textAnchor={i === 0 ? "start" : i === computed.xTicks.length - 1 ? "end" : "middle"}
                className="fill-[#5C5C56] font-mono text-[9.5px]"
              >
                {t.label}
              </text>
            ))}

            {computed.pathB && (
              <path
                d={computed.pathB}
                fill="none"
                stroke="#4F8CFF"
                strokeWidth="2.4"
                strokeLinecap="round"
                strokeLinejoin="round"
                strokeDasharray="6 3"
              />
            )}
            {computed.pathA && (
              <path
                d={computed.pathA}
                fill="none"
                stroke="#111111"
                strokeWidth="2.6"
                strokeLinecap="round"
                strokeLinejoin="round"
              />
            )}

            {hoverMin !== null && (
              <g>
                <line
                  x1={computed.getX(hoverMin)}
                  x2={computed.getX(hoverMin)}
                  y1={padT}
                  y2={padT + innerH}
                  stroke="#111111"
                  strokeWidth="1"
                  strokeDasharray="3 3"
                  opacity="0.4"
                />
                {hoverA && (
                  <circle
                    cx={computed.getX(hoverA.min)}
                    cy={computed.getY(hoverA.val)}
                    r="4.2"
                    fill="#111111"
                    stroke="#FFFFFF"
                    strokeWidth="1.5"
                  />
                )}
                {hoverB && (
                  <circle
                    cx={computed.getX(hoverB.min)}
                    cy={computed.getY(hoverB.val)}
                    r="4.2"
                    fill="#4F8CFF"
                    stroke="#FFFFFF"
                    strokeWidth="1.5"
                  />
                )}
              </g>
            )}
          </svg>

          {hoverMin !== null && (
            <div className="mt-2 flex flex-wrap items-center justify-between gap-2 rounded-lg border border-black/10 bg-white px-3 py-1 font-mono text-[10px] tabular-nums">
              <span className="font-bold text-[#111111]">~{fmtMinute(hoverMin)} IST</span>
              <div className="flex flex-wrap gap-3">
                <span className="font-bold text-[#111111]">
                  {labelA}: {hoverA ? `${fmtNum(hoverA.val, metric.digits)} (${fmtMinute(hoverA.min)})` : "--"}
                </span>
                <span className="font-bold text-[#4F8CFF]">
                  {labelB}: {hoverB ? `${fmtNum(hoverB.val, metric.digits)} (${fmtMinute(hoverB.min)})` : "--"}
                </span>
              </div>
            </div>
          )}
        </>
      )}
    </div>
  )
}

export function DailyInsights({ backendClient, snapshots, dbOnline }) {
  const [apiDays, setApiDays] = useState(null)
  const [viewMode, setViewMode] = useState("table") // "table" | "calendar"
  const [metricKey, setMetricKey] = useState("winRate")
  const [dayA, setDayA] = useState("")
  const [dayB, setDayB] = useState("")
  const [entriesCache, setEntriesCache] = useState({})
  const [calCursor, setCalCursor] = useState(() => {
    const ist = new Date(Date.now() + IST_OFFSET_MS)
    return { year: ist.getUTCFullYear(), month: ist.getUTCMonth() }
  })

  useEffect(() => {
    if (!dbOnline || !backendClient?.getDays) return
    let cancelled = false
    backendClient
      .getDays()
      .then((res) => {
        if (!cancelled && Array.isArray(res?.days)) {
          setApiDays(res.days)
        }
      })
      .catch(() => {
        // Fallback to client-derived summaries from loaded snapshots
      })
    return () => {
      cancelled = true
    }
  }, [backendClient, dbOnline, snapshots.length])

  const fallbackDays = useMemo(() => buildFallbackSummaries(snapshots), [snapshots])
  const days = useMemo(
    () => (apiDays && apiDays.length > 0 ? apiDays : fallbackDays),
    [apiDays, fallbackDays]
  )

  const activeDayA = dayA && days.some((d) => d.date === dayA) ? dayA : days[0]?.date || ""
  const activeDayB =
    dayB && days.some((d) => d.date === dayB)
      ? dayB
      : days[1]?.date || days[0]?.date || ""

  useEffect(() => {
    if (!dbOnline || !backendClient?.getDayEntries) return
    const needed = [activeDayA, activeDayB].filter(
      (d) => d && !entriesCache[d]
    )
    if (needed.length === 0) return

    let cancelled = false
    for (const d of new Set(needed)) {
      backendClient
        .getDayEntries(d)
        .then((res) => {
          if (cancelled || !Array.isArray(res?.entries)) return
          setEntriesCache((prev) => ({ ...prev, [d]: res.entries }))
        })
        .catch(() => {
          // fallback handled below
        })
    }
    return () => {
      cancelled = true
    }
  }, [activeDayA, activeDayB, backendClient, dbOnline, entriesCache])

  const getEntriesFor = (dateKey) => {
    if (!dateKey) return []
    if (entriesCache[dateKey]?.length > 0) return entriesCache[dateKey]
    const fromFallback = fallbackDays.find((d) => d.date === dateKey)
    return fromFallback?.entries || []
  }

  const metric = COMPARE_METRICS.find((m) => m.key === metricKey) || COMPARE_METRICS[0]
  const dayMap = useMemo(() => {
    const m = new Map()
    for (const d of days) m.set(d.date, d)
    return m
  }, [days])

  // Build calendar cells for current month
  const calendarCells = useMemo(() => {
    const first = new Date(Date.UTC(calCursor.year, calCursor.month, 1))
    const startWeekday = first.getUTCDay()
    const daysInMonth = new Date(Date.UTC(calCursor.year, calCursor.month + 1, 0)).getUTCDate()
    const cells = []
    for (let i = 0; i < startWeekday; i++) cells.push(null)
    for (let day = 1; day <= daysInMonth; day++) {
      const mm = String(calCursor.month + 1).padStart(2, "0")
      const dd = String(day).padStart(2, "0")
      const key = `${calCursor.year}-${mm}-${dd}`
      cells.push({ day, key, info: dayMap.get(key) || null })
    }
    return cells
  }, [calCursor, dayMap])

  const monthLabel = new Date(Date.UTC(calCursor.year, calCursor.month, 1)).toLocaleDateString(
    [],
    { month: "long", year: "numeric", timeZone: "UTC" }
  )

  return (
    <div className="mt-6 grid gap-4 lg:grid-cols-12">
      {/* Side-by-side two-day comparison */}
      <Card className="bg-white lg:col-span-7">
        <CardHeader className="pb-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="flex items-center gap-2 text-sm uppercase tracking-wide">
              <GitCompareArrows className="size-4 text-[#4F8CFF]" /> Compare Two Days (IST)
            </CardTitle>
            <select
              value={metricKey}
              onChange={(e) => setMetricKey(e.target.value)}
              className="h-8 rounded-lg border border-black/15 bg-[#F8F8F4] px-2.5 font-mono text-[11px] font-bold text-[#111111]"
            >
              {COMPARE_METRICS.map((m) => (
                <option key={m.key} value={m.key}>
                  {m.label}
                </option>
              ))}
            </select>
          </div>
          <div className="mt-2 flex flex-wrap items-center gap-2">
            <label className="inline-flex items-center gap-1.5 font-mono text-[11px] font-bold">
              <span className="size-2 rounded-full bg-[#111111]" />
              <select
                value={activeDayA}
                onChange={(e) => setDayA(e.target.value)}
                className="h-8 rounded-lg border border-black/15 bg-white px-2 font-mono text-[11px] font-bold"
              >
                {days.length === 0 && <option value="">No days</option>}
                {days.map((d) => (
                  <option key={d.date} value={d.date}>
                    {d.date} ({d.entryCount})
                  </option>
                ))}
              </select>
            </label>
            <span className="font-mono text-[11px] text-[#5C5C56]">vs</span>
            <label className="inline-flex items-center gap-1.5 font-mono text-[11px] font-bold">
              <span className="size-2 rounded-full bg-[#4F8CFF]" />
              <select
                value={activeDayB}
                onChange={(e) => setDayB(e.target.value)}
                className="h-8 rounded-lg border border-black/15 bg-white px-2 font-mono text-[11px] font-bold"
              >
                {days.length === 0 && <option value="">No days</option>}
                {days.map((d) => (
                  <option key={d.date} value={d.date}>
                    {d.date} ({d.entryCount})
                  </option>
                ))}
              </select>
            </label>
          </div>
        </CardHeader>
        <CardContent>
          <DayCompareChart
            entriesA={getEntriesFor(activeDayA)}
            entriesB={getEntriesFor(activeDayB)}
            labelA={activeDayA}
            labelB={activeDayB}
            metric={metric}
          />
        </CardContent>
      </Card>

      {/* Daily breakdown table / calendar */}
      <Card className="bg-white lg:col-span-5">
        <CardHeader className="pb-3">
          <div className="flex flex-wrap items-center justify-between gap-2">
            <CardTitle className="flex items-center gap-2 text-sm uppercase tracking-wide">
              <CalendarDays className="size-4 text-[#FF7A2F]" /> Daily Breakdown
            </CardTitle>
            <div className="inline-flex rounded-full border border-black/12 bg-[#F8F8F4] p-0.5">
              <button
                type="button"
                onClick={() => setViewMode("table")}
                className={`inline-flex cursor-pointer items-center gap-1 rounded-full px-2.5 py-1 font-mono text-[10px] font-bold ${
                  viewMode === "table" ? "bg-[#111111] text-[#C4F041]" : "text-[#5C5C56]"
                }`}
              >
                <Table2 className="size-3" /> Table
              </button>
              <button
                type="button"
                onClick={() => setViewMode("calendar")}
                className={`inline-flex cursor-pointer items-center gap-1 rounded-full px-2.5 py-1 font-mono text-[10px] font-bold ${
                  viewMode === "calendar" ? "bg-[#111111] text-[#C4F041]" : "text-[#5C5C56]"
                }`}
              >
                <CalendarDays className="size-3" /> Calendar
              </button>
            </div>
          </div>
        </CardHeader>

        <CardContent>
          {viewMode === "table" ? (
            <div className="max-h-[260px] overflow-x-auto overflow-y-auto rounded-xl border border-black/10">
              <table className="w-full text-left font-mono text-[11px] tabular-nums">
                <thead className="sticky top-0 bg-[#EFEFEA] text-[10px] uppercase text-[#5C5C56]">
                  <tr>
                    <th className="px-2.5 py-2">Date</th>
                    <th className="px-2 py-2">Pts</th>
                    <th className="px-2 py-2">WR %</th>
                    <th className="px-2 py-2">Best</th>
                    <th className="px-2 py-2">Set</th>
                  </tr>
                </thead>
                <tbody>
                  {days.length === 0 ? (
                    <tr>
                      <td colSpan={5} className="px-3 py-8 text-center text-[#5C5C56]">
                        No daily documents yet.
                      </td>
                    </tr>
                  ) : (
                    days.map((d) => (
                      <tr
                        key={d.date}
                        className="border-t border-black/8 hover:bg-[#FAF9F6]"
                      >
                        <td className="px-2.5 py-2 font-bold text-[#111111] whitespace-nowrap">
                          {d.date}
                        </td>
                        <td className="px-2 py-2">{d.entryCount}</td>
                        <td className="px-2 py-2 whitespace-nowrap">
                          {d.minWinRate !== null && d.maxWinRate !== null
                            ? `${d.minWinRate}–${d.maxWinRate}%`
                            : "--"}
                        </td>
                        <td className="px-2 py-2 font-bold">{fmtNum(d.bestScore, 0)}</td>
                        <td className="px-2 py-2">
                          <div className="flex gap-1">
                            <button
                              type="button"
                              onClick={() => setDayA(d.date)}
                              className={`cursor-pointer rounded px-1.5 py-0.5 text-[9px] font-extrabold ${
                                activeDayA === d.date
                                  ? "bg-[#111111] text-[#C4F041]"
                                  : "bg-black/8 text-[#111111] hover:bg-black/15"
                              }`}
                            >
                              A
                            </button>
                            <button
                              type="button"
                              onClick={() => setDayB(d.date)}
                              className={`cursor-pointer rounded px-1.5 py-0.5 text-[9px] font-extrabold ${
                                activeDayB === d.date
                                  ? "bg-[#4F8CFF] text-white"
                                  : "bg-black/8 text-[#111111] hover:bg-black/15"
                              }`}
                            >
                              B
                            </button>
                          </div>
                        </td>
                      </tr>
                    ))
                  )}
                </tbody>
              </table>
            </div>
          ) : (
            <div>
              <div className="mb-2 flex items-center justify-between">
                <button
                  type="button"
                  onClick={() =>
                    setCalCursor((c) =>
                      c.month === 0
                        ? { year: c.year - 1, month: 11 }
                        : { year: c.year, month: c.month - 1 }
                    )
                  }
                  className="inline-flex size-7 cursor-pointer items-center justify-center rounded-lg border border-black/12 hover:bg-[#EFEFEA]"
                >
                  <ChevronLeft className="size-4" />
                </button>
                <span className="font-mono text-xs font-extrabold text-[#111111]">
                  {monthLabel}
                </span>
                <button
                  type="button"
                  onClick={() =>
                    setCalCursor((c) =>
                      c.month === 11
                        ? { year: c.year + 1, month: 0 }
                        : { year: c.year, month: c.month + 1 }
                    )
                  }
                  className="inline-flex size-7 cursor-pointer items-center justify-center rounded-lg border border-black/12 hover:bg-[#EFEFEA]"
                >
                  <ChevronRight className="size-4" />
                </button>
              </div>
              <div className="grid grid-cols-7 gap-1 text-center font-mono text-[9px] font-bold text-[#5C5C56]">
                {["Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"].map((wd) => (
                  <div key={wd}>{wd}</div>
                ))}
              </div>
              <div className="mt-1 grid grid-cols-7 gap-1">
                {calendarCells.map((cell, idx) => {
                  if (!cell) return <div key={`empty-${idx}`} />
                  const info = cell.info
                  const isA = cell.key === activeDayA
                  const isB = cell.key === activeDayB
                  return (
                    <button
                      key={cell.key}
                      type="button"
                      disabled={!info}
                      onClick={() => {
                        if (!info) return
                        if (activeDayA === cell.key) return
                        setDayB(activeDayA)
                        setDayA(cell.key)
                      }}
                      title={
                        info
                          ? `${cell.key}: ${info.entryCount} entries • WR ${info.minWinRate ?? "--"}–${info.maxWinRate ?? "--"}% • Best ${info.bestScore ?? "--"}`
                          : cell.key
                      }
                      className={`flex h-11 flex-col items-center justify-center rounded-lg border font-mono text-[10px] transition-colors ${
                        info
                          ? isA
                            ? "cursor-pointer border-[#111111] bg-[#111111] text-[#C4F041]"
                            : isB
                            ? "cursor-pointer border-[#4F8CFF] bg-[#4F8CFF] text-white"
                            : "cursor-pointer border-black/15 bg-[#C4F041]/35 text-[#111111] hover:bg-[#C4F041]/60"
                          : "border-transparent bg-[#F8F8F4] text-[#9A9A92]"
                      }`}
                    >
                      <span className="font-extrabold leading-none">{cell.day}</span>
                      {info && (
                        <span className="mt-0.5 text-[8px] leading-none opacity-85">
                          {info.entryCount}p
                        </span>
                      )}
                    </button>
                  )
                })}
              </div>
            </div>
          )}
        </CardContent>
      </Card>
    </div>
  )
}
