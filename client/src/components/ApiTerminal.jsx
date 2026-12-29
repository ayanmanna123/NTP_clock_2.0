import { useEffect, useMemo, useRef, useState } from "react"
import { Pause, Play, Terminal, Trash2 } from "lucide-react"

function methodClass(method) {
  switch (method) {
    case "GET":
      return "text-[#60A5FA]"
    case "PUT":
      return "text-[#C4F041]"
    case "POST":
      return "text-[#FBBF24]"
    case "DELETE":
      return "text-[#F87171]"
    default:
      return "text-[#A1A1AA]"
  }
}

function statusClass(status, ok) {
  if (!ok || status === "ERR") return "text-[#F87171]"
  const code = Number(status)
  if (code >= 200 && code < 300) return "text-[#4ADE80]"
  if (code >= 300 && code < 400) return "text-[#38BDF8]"
  if (code >= 400 && code < 500) return "text-[#FBBF24]"
  if (code >= 500) return "text-[#F87171]"
  return "text-[#D4D4D8]"
}

function latencyClass(ms) {
  if (ms < 120) return "text-[#4ADE80]"
  if (ms < 600) return "text-[#FBBF24]"
  return "text-[#F87171]"
}

const FILTERS = [
  { id: "ALL", label: "ALL" },
  { id: "ESP32", label: "ESP32 LAN" },
  { id: "BACKEND", label: "BACKEND" },
  { id: "PUT", label: "PUT" },
  { id: "ERR", label: "ERRORS" },
]

export function ApiTerminal({ logs = [], onClear, wsLive = false, isConnected = false }) {
  const [filter, setFilter] = useState("ALL")
  const [paused, setPaused] = useState(false)
  const [autoScroll, setAutoScroll] = useState(true)
  const [frozenLogs, setFrozenLogs] = useState([])
  const scrollRef = useRef(null)

  const displaySource = paused ? frozenLogs : logs

  const filtered = useMemo(() => {
    return displaySource.filter((l) => {
      if (filter === "ALL") return true
      if (filter === "ESP32") return l.channel === "ESP32"
      if (filter === "BACKEND") return l.channel === "BACKEND"
      if (filter === "PUT") return l.method === "PUT"
      if (filter === "ERR") return !l.ok || l.status === "ERR" || Number(l.status) >= 400
      return true
    })
  }, [displaySource, filter])

  const stats = useMemo(() => {
    if (filtered.length === 0) return { avgMs: 0, errors: 0, puts: 0 }
    let totalMs = 0
    let errors = 0
    let puts = 0
    for (const l of filtered) {
      totalMs += Number(l.durationMs) || 0
      if (!l.ok || l.status === "ERR" || Number(l.status) >= 400) errors++
      if (l.method === "PUT") puts++
    }
    return {
      avgMs: Math.round(totalMs / filtered.length),
      errors,
      puts,
    }
  }, [filtered])

  useEffect(() => {
    if (!autoScroll || paused) return
    const el = scrollRef.current
    if (el) el.scrollTop = el.scrollHeight
  }, [filtered.length, autoScroll, paused])

  const handleTogglePause = () => {
    if (!paused) {
      setFrozenLogs(logs)
      setPaused(true)
    } else {
      setPaused(false)
      setFrozenLogs([])
    }
  }

  return (
    <div className="mt-6 overflow-hidden rounded-2xl border border-black/20 bg-[#111111] text-[#E4E4E7] shadow-lg">
      {/* Terminal title bar */}
      <div className="flex flex-wrap items-center justify-between gap-2 border-b border-white/10 bg-[#1B1B1B] px-3.5 py-2.5">
        <div className="flex items-center gap-2.5">
          <div className="flex items-center gap-1.5">
            <span className="size-2.5 rounded-full bg-[#FF5F56]" />
            <span className="size-2.5 rounded-full bg-[#FFBD2E]" />
            <span className="size-2.5 rounded-full bg-[#27C93F]" />
          </div>
          <span className="inline-flex items-center gap-1.5 font-mono text-[11px] font-bold text-[#F4F4F5]">
            <Terminal className="size-3.5 text-[#C4F041]" />
            esp32-api-terminal
          </span>
          <span
            className={`inline-flex items-center gap-1 rounded-full px-2 py-0.5 font-mono text-[9px] font-bold ${
              isConnected || wsLive
                ? "bg-[#C4F041]/15 text-[#C4F041]"
                : "bg-white/10 text-[#A1A1AA]"
            }`}
          >
            <span
              className={`size-1.5 rounded-full ${
                isConnected || wsLive ? "bg-[#C4F041]" : "bg-[#71717A]"
              }`}
            />
            {paused ? "PAUSED" : isConnected || wsLive ? "LIVE" : "IDLE"}
          </span>
        </div>

        <div className="flex flex-wrap items-center gap-2 font-mono text-[10px] text-[#A1A1AA] tabular-nums">
          <span>
            Calls: <b className="text-white">{filtered.length}</b>
          </span>
          <span>
            Avg: <b className={latencyClass(stats.avgMs)}>{stats.avgMs}ms</b>
          </span>
          <span>
            PUT: <b className="text-[#C4F041]">{stats.puts}</b>
          </span>
          <span>
            Err: <b className={stats.errors > 0 ? "text-[#F87171]" : "text-white"}>{stats.errors}</b>
          </span>
        </div>
      </div>

      {/* Filters & actions */}
      <div className="flex flex-wrap items-center justify-between gap-2 border-b border-white/10 bg-[#151515] px-3 py-1.5">
        <div className="flex flex-wrap items-center gap-1">
          {FILTERS.map((f) => (
            <button
              key={f.id}
              type="button"
              onClick={() => setFilter(f.id)}
              className={`cursor-pointer rounded-md px-2 py-0.5 font-mono text-[10px] font-bold transition-colors ${
                filter === f.id
                  ? "bg-[#C4F041] text-[#111111]"
                  : "text-[#A1A1AA] hover:bg-white/10 hover:text-white"
              }`}
            >
              {f.label}
            </button>
          ))}
        </div>

        <div className="flex items-center gap-1.5">
          <button
            type="button"
            onClick={() => setAutoScroll((v) => !v)}
            className={`cursor-pointer rounded-md border px-2 py-0.5 font-mono text-[10px] font-bold transition-colors ${
              autoScroll
                ? "border-[#C4F041]/40 bg-[#C4F041]/10 text-[#C4F041]"
                : "border-white/15 text-[#A1A1AA] hover:text-white"
            }`}
          >
            Auto-scroll
          </button>
          <button
            type="button"
            onClick={handleTogglePause}
            className="inline-flex cursor-pointer items-center gap-1 rounded-md border border-white/15 bg-white/5 px-2 py-0.5 font-mono text-[10px] font-bold text-[#E4E4E7] hover:bg-white/10"
          >
            {paused ? <Play className="size-3" /> : <Pause className="size-3" />}
            {paused ? "Resume" : "Pause"}
          </button>
          <button
            type="button"
            onClick={() => {
              setFrozenLogs([])
              onClear?.()
            }}
            className="inline-flex cursor-pointer items-center gap-1 rounded-md border border-white/15 bg-white/5 px-2 py-0.5 font-mono text-[10px] font-bold text-[#F87171] hover:bg-[#F87171]/15"
            title="Clear terminal logs"
          >
            <Trash2 className="size-3" />
            Clear
          </button>
        </div>
      </div>

      {/* Scrollable log stream */}
      <div
        ref={scrollRef}
        className="h-[260px] overflow-x-auto overflow-y-auto px-3 py-2 font-mono text-[11px] leading-[1.65]"
      >
        {filtered.length === 0 ? (
          <div className="flex h-full items-center justify-center text-[#71717A]">
            $ waiting for ESP32 &amp; backend API calls...
          </div>
        ) : (
          filtered.map((l) => (
            <div
              key={l.id}
              className="flex min-w-max items-center gap-2 rounded px-1.5 hover:bg-white/5"
            >
              <span className="text-[#71717A] tabular-nums">[{l.tsIST || "--"}]</span>
              <span
                className={`inline-block w-14 shrink-0 rounded px-1 text-center text-[9px] font-bold ${
                  l.channel === "ESP32"
                    ? "bg-[#C4F041]/15 text-[#C4F041]"
                    : "bg-[#60A5FA]/15 text-[#60A5FA]"
                }`}
              >
                {l.channel}
              </span>
              <span className={`inline-block w-12 shrink-0 font-extrabold ${methodClass(l.method)}`}>
                {l.method}
              </span>
              <span className={`inline-block w-11 shrink-0 font-bold tabular-nums ${statusClass(l.status, l.ok)}`}>
                {l.status}
              </span>
              <span className={`inline-block w-14 shrink-0 text-right font-bold tabular-nums ${latencyClass(l.durationMs)}`}>
                {l.durationMs}ms
              </span>
              <span className="text-[#F4F4F5]">{l.path}</span>
              <span className="text-[#71717A]">
                ({l.caller || "client"}
                {l.bytes ? ` · ${l.bytes}B` : ""}
                {l.error ? ` · ${l.error}` : ""})
              </span>
            </div>
          ))
        )}
      </div>
    </div>
  )
}
