import { useCallback, useEffect, useMemo, useRef, useState } from "react"
import {
  ArrowRight,
  Menu,
  Sparkles,
  Wifi,
  WifiOff,
  X,
} from "lucide-react"
import { Button } from "@/components/ui/button"
import { Badge } from "@/components/ui/badge"
import { HeroMosaic } from "@/components/HeroMosaic"
import { ControlStudio } from "@/components/ControlStudio"
import { AnalyticsSection } from "@/components/AnalyticsSection"
import { ConnectDialog } from "@/components/ConnectDialog"
import { DeleteDbDialog } from "@/components/DeleteDbDialog"
import {
  ArchitectureSection,
  BrandMark,
  ClosingCta,
  FaqSection,
  FeatureTourSection,
  Footer,
  MarqueeBanner,
  WhySection,
} from "@/components/LandingSections"
import {
  DEFAULT_DISPLAY_SETTINGS,
  clearClientApiLogs,
  clearSavedEspUrl,
  createBackendClient,
  createEspClient,
  loadBackendUrl,
  loadSavedEspUrl,
  saveBackendUrl,
  saveEspUrl,
  subscribeApiLogs,
} from "@/lib/esp32Api"

export default function App() {
  const [showLoader, setShowLoader] = useState(true)
  const [mobileMenuOpen, setMobileMenuOpen] = useState(false)
  const [connectOpen, setConnectOpen] = useState(false)
  const [deleteDialogOpen, setDeleteDialogOpen] = useState(false)
  const [deleteReason, setDeleteReason] = useState("manual")
  const [deletingDb, setDeletingDb] = useState(false)
  const [deleteError, setDeleteError] = useState("")

  // Connection state (real-time ESP32 only — no hardcoded demo data)
  const [espUrl, setEspUrl] = useState(() => loadSavedEspUrl())
  const [isConnected, setIsConnected] = useState(false)
  const [connecting, setConnecting] = useState(false)
  const [lastError, setLastError] = useState("")
  
  const [autoPoll, setAutoPoll] = useState(true)
  const [actionToast, setActionToast] = useState("")

  // Live device state (null until fetched from ESP32)
  const [settings, setSettings] = useState(DEFAULT_DISPLAY_SETTINGS)
  const [settingsSynced, setSettingsSynced] = useState(false)

  const [telemetryStatus, setTelemetryStatus] = useState(null)
  const [apiLogs, setApiLogs] = useState([])
  const [gameStatus, setGameStatus] = useState(null)
  const [eventsData, setEventsData] = useState(null)
  const [stopwatch, setStopwatch] = useState({
    active: false,
    elapsed: 0,
    show: false,
  })

  // MongoDB Backend & Timeline Analytics state
  const [backendUrl, setBackendUrl] = useState(() => loadBackendUrl())
  const [backendHealth, setBackendHealth] = useState(null)
  const [snapshots, setSnapshots] = useState([])
  const [totalInRange, setTotalInRange] = useState(0)
  const [analyticsRange, setAnalyticsRange] = useState("24h")
  const [autoLogDb, setAutoLogDb] = useState(() => {
    try {
      return localStorage.getItem("chronoloop_auto_log_db") === "1"
    } catch {
      return false
    }
  })
  const [wsLive, setWsLive] = useState(false)
  const [secondsToNextSave, setSecondsToNextSave] = useState(900)
  const [savingSnapshot, setSavingSnapshot] = useState(false)
  const [loadingAnalytics, setLoadingAnalytics] = useState(false)

  const swStartRef = useRef(0)
  const swBaseRef = useRef(0)
  const swActiveRef = useRef(false)
  const toastTimeoutRef = useRef(null)
  const gameStatusRef = useRef(null)
  const nextAutoSaveAtRef = useRef(0)
  const autoSaveInFlightRef = useRef(false)

  useEffect(() => {
    swActiveRef.current = stopwatch.active
  }, [stopwatch.active])

  useEffect(() => {
    try {
      localStorage.setItem("chronoloop_auto_log_db", autoLogDb ? "1" : "0")
    } catch {
      // ignore storage errors
    }
  }, [autoLogDb])

  useEffect(() => {
    gameStatusRef.current = gameStatus
  }, [gameStatus])

  const client = useMemo(() => createEspClient(espUrl), [espUrl])
  const backendClient = useMemo(() => createBackendClient(backendUrl), [backendUrl])

  const flashToast = useCallback((msg) => {
    setActionToast(msg)
    if (toastTimeoutRef.current) clearTimeout(toastTimeoutRef.current)
    toastTimeoutRef.current = setTimeout(() => setActionToast(""), 3200)
  }, [])

  // Brief playful intro loader
  useEffect(() => {
    const t = setTimeout(() => setShowLoader(false), 680)
    return () => clearTimeout(t)
  }, [])

  // Smooth local stopwatch ticking
  useEffect(() => {
    if (!stopwatch.active) return
    const id = setInterval(() => {
      setStopwatch((prev) => ({
        ...prev,
        elapsed: swBaseRef.current + (Date.now() - swStartRef.current),
      }))
    }, 60)
    return () => clearInterval(id)
  }, [stopwatch.active])

  const applyRemoteSettings = useCallback((st) => {
    if (!st) return
    setSettings({
      displayPower: Boolean(st.power),
      show12h: Boolean(st.show12h),
      show24h: Boolean(st.show24h),
      showDate: Boolean(st.showDate),
      showWeather: Boolean(st.showWeather),
      showHoliday: Boolean(st.showHoliday),
      showBuckets: Boolean(st.showBuckets),
      showCustomText: Boolean(st.showCustomText),
      customText: st.customText || "",
      autoBrightness: Boolean(st.autoBrightness),
      manualBrightness: Number(st.manualBrightness ?? 0),
      enableDeepSleep: Boolean(st.enableDeepSleep),
      deepSleepStart: Number(st.deepSleepStart ?? 3),
      deepSleepEnd: Number(st.deepSleepEnd ?? 7),
    })
    setSettingsSynced(true)
  }, [])

  // Manual sequential refresh (never bursts parallel HTTP requests at single-threaded ESP32)
  const syncFromDevice = useCallback(async () => {
    if (!isConnected) return
    try {
      const gm = await client.getGameStatus()
      if (gm) setGameStatus(gm)
      const sw = await client.getStopwatchStatus().catch(() => null)
      if (sw) {
        swBaseRef.current = sw.elapsed || 0
        swStartRef.current = Date.now()
        setStopwatch({
          active: Boolean(sw.active),
          elapsed: sw.elapsed || 0,
          show: Boolean(sw.show),
        })
      }
      const st = await client.getSettings().catch(() => null)
      if (st) {
        applyRemoteSettings(st)
      } else if (gm) {
        setSettings((prev) => ({
          ...prev,
          showBuckets: Boolean(gm.buckets),
        }))
        setSettingsSynced(false)
      }
      const telem = await client.getTelemetryStatus().catch(() => null)
      if (telem) setTelemetryStatus(telem)
      setLastError("")
    } catch (err) {
      setLastError(
        err.message || "Connection dropped. Check that your ESP32 is powered and reachable."
      )
    }
  }, [isConnected, client, applyRemoteSettings])

  const refreshAnalytics = useCallback(async () => {
    setLoadingAnalytics(true)
    try {
      const health = await backendClient.getHealth()
      setBackendHealth(health)
      if (health.mongoConnected) {
        const res = await backendClient.getSnapshots(analyticsRange, 400)
        setSnapshots(res.snapshots || [])
        setTotalInRange(res.totalInRange || 0)
      }
    } catch {
      setBackendHealth({ ok: false, mongoConnected: false, mongoError: "" })
    } finally {
      setLoadingAnalytics(false)
    }
  }, [backendClient, analyticsRange])

  useEffect(() => {
    let cancelled = false
    backendClient
      .getHealth()
      .then(async (health) => {
        if (cancelled) return
        setBackendHealth(health)
        if (health.mongoConnected) {
          const res = await backendClient.getSnapshots(analyticsRange, 400)
          if (cancelled) return
          setSnapshots(res.snapshots || [])
          setTotalInRange(res.totalInRange || 0)
        }
      })
      .catch(() => {
        if (!cancelled) {
          setBackendHealth({ ok: false, mongoConnected: false, mongoError: "" })
        }
      })
    return () => {
      cancelled = true
    }
  }, [backendClient, analyticsRange])

  const saveGameSnapshot = useCallback(
    async (silent = false) => {
      const latest = gameStatusRef.current
      if (!latest) return
      setSavingSnapshot(true)
      try {
        await backendClient.putSnapshot(latest, espUrl)
        nextAutoSaveAtRef.current = Date.now() + 900 * 1000
        setSecondsToNextSave(900)
        await refreshAnalytics()
        if (!silent) flashToast("Saved live game snapshot to MongoDB!")
      } catch {
        if (!silent) flashToast("Could not post snapshot — check backend & MONGODB_URI.")
      } finally {
        setSavingSnapshot(false)
      }
    },
    [backendClient, espUrl, refreshAnalytics, flashToast]
  )

  // Subscribe to live browser -> ESP32 LAN API call logs
  useEffect(() => {
    return subscribeApiLogs((entry) => {
      setApiLogs((prev) => {
        if (prev.some((l) => l.id === entry.id)) return prev
        const next = [...prev, entry]
        return next.length > 300 ? next.slice(next.length - 300) : next
      })
    })
  }, [])

  // Load recent backend API logs on startup / backend URL change
  useEffect(() => {
    let cancelled = false
    backendClient
      .getLogs()
      .then((res) => {
        if (cancelled || !Array.isArray(res?.logs)) return
        setApiLogs((prev) => {
          const seen = new Set(prev.map((l) => l.id))
          const merged = [...res.logs.filter((l) => !seen.has(l.id)), ...prev]
          merged.sort((a, b) => new Date(a.ts) - new Date(b.ts))
          return merged.length > 300 ? merged.slice(merged.length - 300) : merged
        })
      })
      .catch(() => {
        // ignore if backend offline
      })
    return () => {
      cancelled = true
    }
  }, [backendClient])

  // Real-time WebSocket stream for instant MongoDB graph updates
  useEffect(() => {
    const clean = (backendUrl || "").trim().replace(/\/+$/, "")
    if (!clean) return
    const wsUrl = clean.replace(/^http/i, "ws") + "/ws"

    let ws = null
    let closedByUs = false
    let reconnectTimer = null
    let hasConnectedOnce = false

    const connectWs = () => {
      if (closedByUs) return
      try {
        ws = new WebSocket(wsUrl)
      } catch {
        setWsLive(false)
        reconnectTimer = setTimeout(connectWs, 4000)
        return
      }

      ws.onopen = () => {
        if (!closedByUs) {
          setWsLive(true)
          if (hasConnectedOnce) {
            refreshAnalytics()
          }
          hasConnectedOnce = true
        }
      }

      ws.onmessage = (event) => {
        try {
          const msg = JSON.parse(event.data)
          if (msg.type === "snapshot:created" && msg.snapshot) {
            setSnapshots((prev) => {
              const id = msg.snapshot._id
              if (id && prev.some((p) => p._id === id)) return prev
              const next = [...prev, msg.snapshot]
              return next.length > 400 ? next.slice(next.length - 400) : next
            })
            setTotalInRange((n) => n + 1)
            setBackendHealth((prev) => ({
              ...(prev || { ok: true, mongoConnected: true }),
              ok: true,
              mongoConnected: true,
              totalSnapshots:
                typeof msg.totalSnapshots === "number"
                  ? msg.totalSnapshots
                  : (prev?.totalSnapshots || 0) + 1,
              totalDays:
                typeof msg.totalDays === "number"
                  ? msg.totalDays
                  : prev?.totalDays || 1,
              lastSavedAt: msg.lastSavedAt || msg.snapshot.recordedAt,
            }))
          } else if (msg.type === "snapshots:cleared") {
            setSnapshots([])
            setTotalInRange(0)
            setBackendHealth((prev) =>
              prev ? { ...prev, totalSnapshots: 0, totalDays: 0, lastSavedAt: null } : prev
            )
          } else if (msg.type === "api:log" && msg.log) {
            setApiLogs((prev) => {
              if (prev.some((l) => l.id === msg.log.id)) return prev
              const next = [...prev, msg.log]
              return next.length > 300 ? next.slice(next.length - 300) : next
            })
          } else if (msg.type === "api:logs:cleared") {
            setApiLogs((prev) => prev.filter((l) => l.channel !== "BACKEND"))
          }
        } catch {
          // ignore malformed frames
        }
      }

      ws.onclose = () => {
        setWsLive(false)
        if (!closedByUs) {
          reconnectTimer = setTimeout(connectWs, 3500)
        }
      }

      ws.onerror = () => {
        ws?.close()
      }
    }

    connectWs()
    return () => {
      closedByUs = true
      if (reconnectTimer) clearTimeout(reconnectTimer)
      ws?.close()
      setWsLive(false)
    }
  }, [backendUrl, refreshAnalytics])

  // Automatic 15-minute POST to MongoDB whenever enabled & connected to ESP32
  useEffect(() => {
    if (!autoLogDb || !isConnected) {
      nextAutoSaveAtRef.current = 0
      return
    }
    if (!nextAutoSaveAtRef.current) {
      nextAutoSaveAtRef.current = Date.now() + 900 * 1000
    }
    const tick = setInterval(() => {
      const remainingSec = Math.max(0, Math.ceil((nextAutoSaveAtRef.current - Date.now()) / 1000))
      setSecondsToNextSave(remainingSec)
      if (remainingSec <= 0 && !autoSaveInFlightRef.current && gameStatusRef.current) {
        autoSaveInFlightRef.current = true
        nextAutoSaveAtRef.current = Date.now() + 900 * 1000
        saveGameSnapshot(true).finally(() => {
          autoSaveInFlightRef.current = false
        })
      }
    }, 1000)
    return () => clearInterval(tick)
  }, [autoLogDb, isConnected, saveGameSnapshot])

  // Single sequential ESP32 scheduler (strictly 1 HTTP request in flight at a time — no bursts)
  //   /game/status      -> 750ms when Game Mode is ON, 2.5s when OFF
  //   /stopwatch/status -> 1.5s when running, 5s when idle
  //   /settings         -> 15s (also updated immediately on Save)
  //   /telemetry/status -> 15s
  useEffect(() => {
    if (!isConnected || !autoPoll) return
    let cancelled = false
    let timerId = null

    const now = Date.now()
    const due = {
      game: now + 750,
      sw: now + 3500,
      settings: now + 15000,
      telem: now + 15000,
    }
    let consecutiveFailures = 0

    const scheduleNext = () => {
      if (cancelled) return
      const nextDue = Math.min(due.game, due.sw, due.settings, due.telem)
      const waitMs = Math.max(120, nextDue - Date.now())
      timerId = setTimeout(runTick, waitMs)
    }

    const runTick = async () => {
      if (cancelled) return
      if (document.hidden) {
        timerId = setTimeout(runTick, 1500)
        return
      }

      const t = Date.now()
      // Pick the single most overdue endpoint
      const tasks = [
        { key: "game", at: due.game },
        { key: "sw", at: due.sw },
        { key: "settings", at: due.settings },
        { key: "telem", at: due.telem },
      ].sort((a, b) => a.at - b.at)

      const picked = tasks[0]
      if (picked.at > t) {
        scheduleNext()
        return
      }

      try {
        if (picked.key === "game") {
          const gm = await client.getGameStatus()
          if (!cancelled && gm) {
            consecutiveFailures = 0
            setGameStatus(gm)
            setLastError("")
          }
          due.game = Date.now() + (gm?.enabled ? 750 : 2500)
        } else if (picked.key === "sw") {
          const sw = await client.getStopwatchStatus()
          if (!cancelled && sw) {
            consecutiveFailures = 0
            swBaseRef.current = sw.elapsed || 0
            swStartRef.current = Date.now()
            setStopwatch({
              active: Boolean(sw.active),
              elapsed: sw.elapsed || 0,
              show: Boolean(sw.show),
            })
          }
          due.sw = Date.now() + (sw?.active || swActiveRef.current ? 1500 : 5000)
        } else if (picked.key === "settings") {
          const st = await client.getSettings()
          if (!cancelled && st) {
            consecutiveFailures = 0
            applyRemoteSettings(st)
          }
          due.settings = Date.now() + 15000
        } else if (picked.key === "telem") {
          const telem = await client.getTelemetryStatus()
          if (!cancelled && telem) {
            consecutiveFailures = 0
            setTelemetryStatus(telem)
          }
          due.telem = Date.now() + 15000
        }
      } catch (err) {
        consecutiveFailures += 1
        const backoffMs = Math.min(15000, 2500 * Math.pow(2, Math.max(0, consecutiveFailures - 1)))
        const retryMs = picked.key === "game" ? backoffMs : Math.max(backoffMs, 15000)
        due[picked.key] = Date.now() + retryMs
        if (consecutiveFailures >= 3 && !cancelled) {
          setLastError(
            err.message || "ESP32 stopped responding. Check power, Wi-Fi, or reboot the clock."
          )
          setIsConnected(false)
          return
        }
        if (!cancelled && picked.key === "game") {
          setLastError(
            err.message || "Connection dropped. Check that your ESP32 is powered and reachable."
          )
        }
      }

      scheduleNext()
    }

    scheduleNext()
    return () => {
      cancelled = true
      if (timerId) clearTimeout(timerId)
    }
  }, [isConnected, autoPoll, client, applyRemoteSettings])

  // Connect handler (saves IP in localStorage immediately and fetches real ESP32 state)
  const handleConnect = async (nextUrl) => {
    saveEspUrl(nextUrl)
    setEspUrl(nextUrl)
    setConnecting(true)
    setLastError("")
    const targetClient = createEspClient(nextUrl)
    try {
      const gm = await targetClient.getGameStatus()
      if (gm) setGameStatus(gm)
      const sw = await targetClient.getStopwatchStatus().catch(() => null)
      const st = await targetClient.getSettings().catch(() => null)
      // Defer /events (SPIFFS read) until the user opens the Holidays & Birthdays tab
      const telem = await targetClient.getTelemetryStatus().catch(() => null)
      if (telem) setTelemetryStatus(telem)
      if (st) {
        applyRemoteSettings(st)
      } else {
        setSettingsSynced(false)
        setSettings((prev) => ({
          ...prev,
          displayPower: true,
          showBuckets: Boolean(gm?.buckets),
        }))
      }
      if (sw) {
        swBaseRef.current = sw.elapsed || 0
        swStartRef.current = Date.now()
        setStopwatch({
          active: Boolean(sw.active),
          elapsed: sw.elapsed || 0,
          show: Boolean(sw.show),
        })
      }
      setIsConnected(true)
      setConnectOpen(false)
      flashToast(`Connected live to ESP32 at ${nextUrl}`)
    } catch (err) {
      setIsConnected(false)
      setLastError(
        err.name === "AbortError"
          ? "Timed out after 2.8s. Verify the IP shown on the LED matrix and same Wi-Fi network."
          : `Request blocked or unreachable (${err.message || "network error"}). Ensure your ESP32 is online and Insecure content is allowed for this site.`
      )
    } finally {
      setConnecting(false)
    }
  }

  const handleDisconnect = () => {
    setIsConnected(false)
    setTelemetryStatus(null)
    setGameStatus(null)
    setEventsData(null)
    setSettings(DEFAULT_DISPLAY_SETTINGS)
    setSettingsSynced(false)
    setLastError("")
    flashToast("Disconnected from ESP32.")
  }

  // Auto-reconnect on page load if a real ESP32 URL was previously saved
  useEffect(() => {
    const saved = loadSavedEspUrl()
    if (!saved) return
    let cancelled = false
    const tc = createEspClient(saved)
    ;(async () => {
      try {
        const gm = await tc.getGameStatus()
        if (cancelled) return
        if (gm) setGameStatus(gm)
        const sw = await tc.getStopwatchStatus().catch(() => null)
        if (cancelled) return
        const st = await tc.getSettings().catch(() => null)
        if (cancelled) return
        // Defer /events (SPIFFS read) until the user opens the Holidays & Birthdays tab
        const telem = await tc.getTelemetryStatus().catch(() => null)
        if (cancelled) return
        if (telem) setTelemetryStatus(telem)
        if (st) {
          applyRemoteSettings(st)
        } else {
          setSettingsSynced(false)
          setSettings((prev) => ({
            ...prev,
            displayPower: true,
            showBuckets: Boolean(gm?.buckets),
          }))
        }
        if (sw) {
          swBaseRef.current = sw.elapsed || 0
          swStartRef.current = Date.now()
          setStopwatch({
            active: Boolean(sw.active),
            elapsed: sw.elapsed || 0,
            show: Boolean(sw.show),
          })
        }
        setIsConnected(true)
      } catch {
        // leave disconnected silently until user clicks Connect
      }
    })()
    return () => {
      cancelled = true
    }
  }, [applyRemoteSettings])

  // Control actions (real ESP32 fetch only — parses real JSON response)
  const handleSaveDisplay = async () => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    try {
      const updated = await client.saveDisplay(settings)
      applyRemoteSettings(updated)
      flashToast("Saved display settings to ESP32 EEPROM!")
    } catch (err) {
      flashToast(
        `Failed to save display settings (${err?.message || "check ESP32 firmware & Wi-Fi"}).`
      )
    }
  }

  const handleSaveAdvanced = async () => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    try {
      const updated = await client.saveAdvanced(settings)
      applyRemoteSettings(updated)
      flashToast("Saved custom text, brightness & deep sleep to ESP32 EEPROM!")
    } catch (err) {
      flashToast(
        `Failed to save advanced settings (${err?.message || "flash updated NTP_clock_2.0.ino"}).`
      )
    }
  }

  const handleSleep = async (params) => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    try {
      const msg = await client.sleep(params)
      flashToast(msg || "Deep sleep command sent to ESP32.")
    } catch (err) {
      flashToast(`Could not trigger /sleep (${err?.message || "check Wi-Fi & firmware"}).`)
    }
  }

  const handleStopwatchAction = async (action, showVal) => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    if (action === "start") {
      swBaseRef.current = stopwatch.elapsed
      swStartRef.current = Date.now()
      setStopwatch((s) => ({ ...s, active: true }))
    } else if (action === "stop") {
      swBaseRef.current = stopwatch.elapsed
      setStopwatch((s) => ({ ...s, active: false }))
    } else if (action === "reset") {
      swBaseRef.current = 0
      setStopwatch((s) => ({ ...s, active: false, elapsed: 0 }))
    } else if (action === "toggle_show") {
      setStopwatch((s) => ({ ...s, show: Boolean(showVal) }))
    }
    try {
      await client.stopwatchAction(action, showVal)
      flashToast(`Sent /stopwatch?action=${action} to ESP32.`)
    } catch {
      flashToast("Stopwatch request failed — check ESP32 link.")
    }
  }

  const handleBucketAction = async (payload) => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    if (typeof payload.show === "boolean") {
      setSettings((s) => ({ ...s, showBuckets: payload.show }))
    }
    try {
      await client.bucketsAction(payload)
      flashToast(`Triggered /buckets ${payload.action || "toggle"} on ESP32!`)
    } catch {
      flashToast("Failed to reach /buckets on ESP32.")
    }
  }

  const handleRefreshEvents = async () => {
    if (!isConnected) return
    try {
      const ev = await client.getEvents()
      setEventsData(ev)
      flashToast("Reloaded holidays & birthdays from ESP32 SPIFFS.")
    } catch {
      flashToast("Could not load /events — flash updated NTP_clock_2.0.ino.")
    }
  }

  const handleSaveHolidaysCsv = async (csvText) => {
    const ev = await client.saveHolidaysCsv(csvText)
    setEventsData(ev)
  }

  const handleSaveBirthdaysCsv = async (csvText) => {
    const ev = await client.saveBirthdaysCsv(csvText)
    setEventsData(ev)
  }

  const handleGameAction = async (payload) => {
    if (!isConnected) {
      setConnectOpen(true)
      return
    }
    try {
      const next = await client.gameAction(payload)
      setGameStatus(next)
      if (payload.resetAi) {
        setDeleteReason("resetAi")
        setDeleteError("")
        setDeleteDialogOpen(true)
        flashToast("AI brain reset to Level 1. Enter password to clear MongoDB history.")
      } else {
        flashToast("Synced AI Game state with ESP32!")
      }
    } catch {
      flashToast("Failed to reach /game on ESP32.")
    }
  }

  const jumpToStudio = () => {
    document.getElementById("studio")?.scrollIntoView({ behavior: "smooth" })
  }

  return (
    <div className="grid-paper relative min-h-screen overflow-x-hidden text-[#111111]">
      {/* Brief Loopsii-style intro loader */}
      {showLoader && (
        <div
          className="fixed inset-0 z-[100] flex flex-col items-center justify-center bg-[#F5F5F0] grid-paper"
          style={{ animation: "loader-exit 0.4s ease forwards 0.28s" }}
        >
          <div className="relative flex items-center justify-center">
            <span className="animate-orbit absolute size-24 rounded-full border-2 border-dashed border-black/20" />
            <BrandMark size="lg" />
          </div>
          <p className="mt-6 font-hand text-2xl font-bold text-[#111111]">
            syncing your desk clock...
          </p>
        </div>
      )}

      {/* Floating Pill Navbar (Loopsii signature) */}
      <header className="fixed left-0 right-0 top-3 z-40 px-3 sm:top-4 sm:px-4">
        <nav className="mx-auto flex max-w-5xl items-center justify-between gap-2 rounded-full border border-black/14 bg-[#F5F5F0]/90 px-2.5 py-2 backdrop-blur-md loop-shadow-pill sm:px-3">
          <a href="#top" className="flex shrink-0 items-center gap-2 pl-0.5 sm:pl-1">
            <BrandMark size="sm" />
            <span className="text-sm font-extrabold tracking-tight text-[#111111]">
              ChronoLoop
            </span>
          </a>

          <div className="hidden items-center gap-0.5 lg:flex">
            {[
              { href: "#studio", label: "Live Studio" },
              { href: "#analytics", label: "Timeline" },
              { href: "#why", label: "Why" },
              { href: "#features", label: "Features" },
              { href: "#architecture", label: "Pinout & API" },
              { href: "#faq", label: "FAQ" },
            ].map((link) => (
              <a
                key={link.href}
                href={link.href}
                className="whitespace-nowrap rounded-full px-3 py-1.5 text-xs font-semibold text-[#4E4E49] transition-colors hover:bg-black/5 hover:text-[#111111]"
              >
                {link.label}
              </a>
            ))}
          </div>

          <div className="flex shrink-0 items-center gap-1.5 sm:gap-2">
            <button
              type="button"
              onClick={() => setConnectOpen(true)}
              className="hidden items-center gap-1.5 rounded-full border border-black/12 bg-white px-2.5 py-1 text-[11px] font-bold sm:inline-flex hover:bg-[#EFEFEA]"
            >
              <span
                className={`size-2 rounded-full ${
                  isConnected ? "bg-[#34C759]" : "bg-[#FF7A2F]"
                }`}
                style={{ animation: "pulse-dot 1.8s ease-in-out infinite" }}
              />
              {isConnected ? "ESP32 Online" : "Offline"}
            </button>
            <Button
              onClick={() => setConnectOpen(true)}
              className="h-8 rounded-full border border-black/15 bg-[#C4F041] px-3 text-xs font-extrabold text-[#111111] hover:bg-[#B4E22E] sm:px-4"
            >
              {isConnected ? <Wifi className="size-3.5" /> : <WifiOff className="size-3.5" />}
              <span>{isConnected ? "Connected" : "Connect"}</span>
              {!isConnected && <span className="hidden sm:inline">&nbsp;ESP32</span>}
            </Button>
            <button
              type="button"
              aria-label="Toggle Menu"
              onClick={() => setMobileMenuOpen((v) => !v)}
              className="inline-flex size-8 items-center justify-center rounded-full border border-black/12 bg-white lg:hidden"
            >
              {mobileMenuOpen ? <X className="size-4" /> : <Menu className="size-4" />}
            </button>
          </div>
        </nav>

        {/* Mobile & Tablet dropdown */}
        {mobileMenuOpen && (
          <div className="mx-auto mt-2 flex max-w-sm flex-col gap-1 rounded-3xl border border-black/14 bg-white p-3 loop-shadow lg:hidden">
            {[
              { href: "#studio", label: "Live Studio" },
              { href: "#analytics", label: "Timeline" },
              { href: "#why", label: "Why ChronoLoop" },
              { href: "#features", label: "Features" },
              { href: "#architecture", label: "Pinout & API" },
              { href: "#faq", label: "FAQ" },
            ].map((link) => (
              <a
                key={link.href}
                href={link.href}
                onClick={() => setMobileMenuOpen(false)}
                className="rounded-xl px-3.5 py-2.5 text-sm font-bold text-[#111111] hover:bg-[#C4F041]/40"
              >
                {link.label}
              </a>
            ))}
          </div>
        )}
      </header>

      {/* HERO SECTION */}
      <main id="top">
        <section className="relative mx-auto flex min-h-[100svh] w-full max-w-[1440px] flex-col justify-between px-4 pb-9 pt-20 sm:px-6 sm:pb-10 sm:pt-22">
          {/* Playful orbiting Loopsii geometric shapes */}
          <div className="pointer-events-none absolute inset-x-0 top-16 mx-auto max-w-5xl">
            <span
              style={{ "--rot": "-14deg" }}
              className="animate-float-slow absolute left-4 top-6 hidden size-12 rounded-2xl border-2 border-black/15 bg-[#C4F041] md:block"
            />
            <span
              style={{ "--rot": "10deg" }}
              className="animate-float-alt absolute right-8 top-4 hidden size-11 rounded-full border-2 border-black/15 bg-[#FF7A2F] md:block"
            />
            <span
              style={{ "--rot": "18deg" }}
              className="animate-float-alt absolute left-16 top-44 hidden h-7 w-14 rounded-full border-2 border-black/15 bg-[#4F8CFF] lg:block"
            />
            <span
              style={{ "--rot": "-18deg" }}
              className="animate-float-slow absolute right-20 top-48 hidden size-9 rotate-45 rounded-xl border-2 border-black/15 bg-[#9DB89A] lg:block"
            />
          </div>

          <div className="relative z-10 mx-auto my-auto max-w-4xl py-2 text-center">
            <p className="font-hand text-2xl sm:text-[1.75rem] font-bold text-[#4F8CFF]">
              meet your desk&apos;s smartest timepiece
            </p>

            <h1 className="mt-1 text-[2.15rem] sm:text-5xl lg:text-[4.15rem] font-extrabold tracking-[-0.045em] leading-[1.02] sm:leading-[0.98] text-[#111111]">
              Your ESP32 clock,
              <br />
              now in{" "}
              <span className="relative inline-block">
                <span className="relative z-10 px-2">full control.</span>
                <span className="absolute inset-x-0 bottom-1 top-2 -z-0 -rotate-1 rounded-2xl bg-[#C4F041] border border-black/15" />
              </span>
            </h1>

            <p className="mx-auto mt-4 max-w-2xl text-sm sm:text-base font-medium text-[#54544E] leading-relaxed">
              Connect straight to your ESP32 over local Wi-Fi—sync NTP time, watch live weather
              &amp; AQI, run water-bucket physics, train the on-device AI game, and monitor
              telemetry with zero cloud.
            </p>

            <div className="mt-6 flex flex-wrap items-center justify-center gap-3">
              <Button
                onClick={() => setConnectOpen(true)}
                className="h-11 rounded-full border border-black/15 bg-[#C4F041] px-6 text-sm font-extrabold text-[#111111] shadow-md hover:bg-[#B4E22E]"
              >
                <Wifi className="size-4" /> Connect over Wi-Fi
              </Button>
              <Button
                variant="outline"
                onClick={jumpToStudio}
                className="h-11 rounded-full border-black/15 bg-white px-6 text-sm font-bold text-[#111111] shadow-sm hover:bg-[#111111] hover:text-[#C4F041]"
              >
                Open Live Studio <ArrowRight className="size-4" />
              </Button>
            </div>
          </div>

          {/* Loopsii-style animated geometric blueprint mosaic */}
          <HeroMosaic
            isConnected={isConnected}
            statusLabel={
              isConnected
                ? !settings.displayPower
                  ? "OFF"
                  : stopwatch.show
                    ? "STOPWATCH"
                    : gameStatus?.enabled
                      ? "GAME"
                      : settings.showBuckets
                        ? "BUCKETS"
                        : "CLOCK"
                : ""
            }
          />
        </section>

        {/* Marquee Divider */}
        <MarqueeBanner />

        {/* LIVE ESP32 CONTROL STUDIO */}
        <section id="studio" className="mx-auto max-w-6xl px-3 py-14 sm:px-6 sm:py-20 lg:py-24">
          <div className="mb-10 flex flex-col gap-3 md:flex-row md:items-end md:justify-between">
            <div>
              <p className="font-hand text-2xl sm:text-3xl font-bold text-[#FF7A2F]">
                interactive control cockpit
              </p>
              <h2 className="mt-1 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.02]">
                Control everything{" "}
                <span className="font-serif-italic font-normal">over Wi-Fi.</span>
              </h2>
            </div>
            <div className="flex items-center gap-2">
              <Badge variant={isConnected ? "lime" : "outline"} className="px-3 py-1">
                <Sparkles className="size-3" />
                {isConnected ? "Live ESP32 Telemetry" : "Waiting for ESP32"}
              </Badge>
            </div>
          </div>

          <ControlStudio
            espUrl={espUrl}
            isConnected={isConnected}
            settings={settings}
            settingsSynced={settingsSynced}
            onSettingsChange={setSettings}
            onSaveDisplay={handleSaveDisplay}
            onSaveAdvanced={handleSaveAdvanced}
            onSleep={handleSleep}
            stopwatch={stopwatch}
            onStopwatchAction={handleStopwatchAction}
            onBucketAction={handleBucketAction}
            gameStatus={gameStatus}
            onGameAction={handleGameAction}
            eventsData={eventsData}
            onSaveHolidaysCsv={handleSaveHolidaysCsv}
            onSaveBirthdaysCsv={handleSaveBirthdaysCsv}
            onRefreshEvents={handleRefreshEvents}
            onToast={flashToast}
            deviceMode={
              !settings.displayPower
                ? "OFF"
                : stopwatch.show
                  ? "STOPWATCH"
                  : gameStatus?.enabled
                    ? "GAME"
                    : settings.showBuckets
                      ? "BUCKETS"
                      : "CLOCK"
            }
            autoPoll={autoPoll}
            onAutoPollChange={setAutoPoll}
            onOpenConnect={() => setConnectOpen(true)}
            onRefresh={syncFromDevice}
            actionToast={actionToast}
          />
        </section>

        <AnalyticsSection
          backendUrl={backendUrl}
          onBackendUrlChange={(next) => {
            const clean = next.trim()
            if (!clean) return
            saveBackendUrl(clean)
            setBackendUrl(clean)
          }}
          backendHealth={backendHealth}
          wsLive={wsLive}
          snapshots={snapshots}
          totalInRange={totalInRange}
          range={analyticsRange}
          onRangeChange={setAnalyticsRange}
          autoLogDb={autoLogDb}
          onAutoLogDbChange={setAutoLogDb}
          secondsToNextSave={secondsToNextSave}
          isConnected={isConnected}
          hasGameData={Boolean(gameStatus)}
          liveData={gameStatus}
          telemetryStatus={telemetryStatus}
          apiLogs={apiLogs}
          backendClient={backendClient}
          onClearApiLogs={async () => {
            clearClientApiLogs()
            setApiLogs([])
            try {
              await backendClient.clearLogs()
            } catch {
              // ignore if backend offline
            }
          }}
          onSaveNow={() => saveGameSnapshot(false)}
          onRefresh={refreshAnalytics}
          onClearHistory={() => {
            setDeleteReason("manual")
            setDeleteError("")
            setDeleteDialogOpen(true)
          }}
          savingNow={savingSnapshot}
          loading={loadingAnalytics}
        />

        <WhySection />
        <FeatureTourSection onJumpToStudio={jumpToStudio} />
        <ArchitectureSection />
        <FaqSection />
        <ClosingCta
          onOpenConnect={() => setConnectOpen(true)}
          onJumpToStudio={jumpToStudio}
        />
      </main>

      <Footer />

      <ConnectDialog
        open={connectOpen}
        onOpenChange={setConnectOpen}
        espUrl={espUrl}
        isConnected={isConnected}
        lastError={lastError}
        connecting={connecting}
        onConnect={handleConnect}
        onDisconnect={handleDisconnect}
        onForgetIp={() => {
          clearSavedEspUrl()
          setEspUrl("")
          handleDisconnect()
          flashToast("Cleared saved ESP32 IP from local storage.")
        }}
      />

      <DeleteDbDialog
        open={deleteDialogOpen}
        onOpenChange={(open) => {
          setDeleteDialogOpen(open)
          if (!open) setDeleteError("")
        }}
        reason={deleteReason}
        deleting={deletingDb}
        error={deleteError}
        onConfirm={async (password) => {
          setDeletingDb(true)
          setDeleteError("")
          try {
            await backendClient.clearSnapshots(password)
            setSnapshots([])
            setTotalInRange(0)
            nextAutoSaveAtRef.current = Date.now() + 900 * 1000
            setSecondsToNextSave(900)
            await refreshAnalytics()
            setDeleteDialogOpen(false)
            flashToast("Cleared all stored MongoDB snapshots.")
          } catch (err) {
            setDeleteError(err?.message || "Failed to delete MongoDB data.")
          } finally {
            setDeletingDb(false)
          }
        }}
      />
    </div>
  )
}
