import { useMemo, useState } from "react"
import {
  Cake,
  CalendarDays,
  Check,
  KeyRound,
  Loader2,
  Pencil,
  Plus,
  RefreshCw,
  Trash2,
  WifiOff,
  X,
} from "lucide-react"
import { Badge } from "@/components/ui/badge"
import { Button } from "@/components/ui/button"
import { Card, CardContent } from "@/components/ui/card"
import { Input } from "@/components/ui/input"
import { Switch } from "@/components/ui/switch"
import {
  eventsToCsv,
  fetchIndiaHolidays,
  loadCalendarificKey,
  saveCalendarificKey,
} from "@/lib/esp32Api"

const MONTHS = [
  "Jan", "Feb", "Mar", "Apr", "May", "Jun",
  "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
]

function formatDayMonth(day, month) {
  return `${String(day).padStart(2, "0")} ${MONTHS[(month || 1) - 1] || ""}`
}

function daysUntilNext(day, month) {
  const now = new Date()
  const today = new Date(now.getFullYear(), now.getMonth(), now.getDate())
  let target = new Date(now.getFullYear(), month - 1, day)
  if (target < today) {
    target = new Date(now.getFullYear() + 1, month - 1, day)
  }
  return Math.round((target - today) / 86400000)
}

export function HolidaysManager({
  isConnected,
  eventsData,
  onSaveHolidaysCsv,
  onSaveBirthdaysCsv,
  onRefreshEvents,
  onOpenConnect,
  onToast,
}) {
  const [apiKey, setApiKey] = useState(() => loadCalendarificKey())
  const [year, setYear] = useState(() => new Date().getFullYear())
  const [includeAll, setIncludeAll] = useState(false)
  const [syncing, setSyncing] = useState(false)
  const [savingBdays, setSavingBdays] = useState(false)
  const [errorMsg, setErrorMsg] = useState("")

  // Add/Edit Birthday form state
  const [editingIdx, setEditingIdx] = useState(null)
  const [bName, setBName] = useState("")
  const [bDay, setBDay] = useState("")
  const [bMonth, setBMonth] = useState("")

  const holidays = useMemo(() => eventsData?.holidays || [], [eventsData])
  const birthdays = useMemo(() => eventsData?.birthdays || [], [eventsData])

  const upcomingHolidays = useMemo(() => {
    return [...holidays]
      .map((h) => ({ ...h, inDays: daysUntilNext(h.day, h.month) }))
      .sort((a, b) => a.inDays - b.inDays)
  }, [holidays])

  const sortedBirthdays = useMemo(() => {
    return birthdays
      .map((b, origIdx) => ({ ...b, origIdx, inDays: daysUntilNext(b.day, b.month) }))
      .sort((a, b) => a.inDays - b.inDays)
  }, [birthdays])

  const handleApiKeyChange = (val) => {
    setApiKey(val)
    saveCalendarificKey(val)
  }

  const handleAutoSyncHolidays = async () => {
    if (!isConnected) {
      onOpenConnect?.()
      return
    }
    setErrorMsg("")
    setSyncing(true)
    try {
      const result = await fetchIndiaHolidays({ apiKey, year, includeAll })
      const csv = eventsToCsv(result.holidays, `#YEAR=${result.year}`)
      await onSaveHolidaysCsv(csv)
      onToast?.(
        `Synced ${result.holidays.length} India holidays for ${result.year} to ESP32 SPIFFS! Friends' birthdays untouched.`
      )
    } catch (err) {
      setErrorMsg(err?.message || "Holiday sync failed.")
    } finally {
      setSyncing(false)
    }
  }

  const persistBirthdays = async (nextList, message) => {
    if (!isConnected) {
      onOpenConnect?.()
      return
    }
    setErrorMsg("")
    setSavingBdays(true)
    try {
      const csv = eventsToCsv(nextList)
      await onSaveBirthdaysCsv(csv)
      onToast?.(message)
    } catch (err) {
      setErrorMsg(err?.message || "Could not save /birthdays.csv to ESP32.")
    } finally {
      setSavingBdays(false)
    }
  }

  const handleSubmitBirthday = async (e) => {
    e.preventDefault()
    const cleanName = bName.trim()
    const d = Number(bDay)
    const m = Number(bMonth)
    if (!cleanName || d < 1 || d > 31 || m < 1 || m > 12) {
      setErrorMsg("Enter a valid name, day (1–31), and month (1–12).")
      return
    }

    const next = [...birthdays]
    if (editingIdx !== null && editingIdx >= 0 && editingIdx < next.length) {
      next[editingIdx] = { day: d, month: m, name: cleanName }
      await persistBirthdays(next, `Updated ${cleanName}'s birthday in ESP32 SPIFFS!`)
    } else {
      next.push({ day: d, month: m, name: cleanName })
      await persistBirthdays(next, `Added ${cleanName}'s birthday to ESP32 SPIFFS!`)
    }
    setEditingIdx(null)
    setBName("")
    setBDay("")
    setBMonth("")
  }

  const handleEdit = (item) => {
    setEditingIdx(item.origIdx)
    setBName(item.name)
    setBDay(String(item.day))
    setBMonth(String(item.month))
  }

  const handleDelete = async (origIdx, name) => {
    const next = birthdays.filter((_, i) => i !== origIdx)
    await persistBirthdays(next, `Removed ${name} from /birthdays.csv.`)
    if (editingIdx === origIdx) {
      setEditingIdx(null)
      setBName("")
      setBDay("")
      setBMonth("")
    }
  }

  return (
    <div className="flex flex-col gap-4">
      {!isConnected && (
        <div className="flex flex-wrap items-center justify-between gap-3 rounded-2xl border border-black/14 bg-[#FFF1A8] px-4 py-3 text-xs font-bold text-[#111111]">
          <span className="flex items-center gap-2">
            <WifiOff className="size-4 shrink-0" />
            Connect your ESP32 to load and sync <code className="font-mono">/holidays.csv</code>{" "}
            &amp; <code className="font-mono">/birthdays.csv</code> on SPIFFS.
          </span>
          <Button
            size="sm"
            onClick={onOpenConnect}
            className="h-8 rounded-full bg-[#111111] px-4 text-xs font-bold text-[#C4F041] hover:bg-[#222222]"
          >
            Connect ESP32
          </Button>
        </div>
      )}

      {errorMsg && (
        <div className="flex items-center justify-between gap-2 rounded-xl border border-[#E5484D]/40 bg-[#E5484D]/10 px-4 py-2.5 text-xs font-semibold text-[#B0262A]">
          <span>{errorMsg}</span>
          <button type="button" onClick={() => setErrorMsg("")} className="p-0.5">
            <X className="size-3.5" />
          </button>
        </div>
      )}

      <div className="grid gap-4 lg:grid-cols-2">
        {/* AUTO-SYNC PUBLIC HOLIDAYS (ELECTRIC LIME) */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#C4F041] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <CalendarDays className="size-4" /> India Public Holidays
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/75">
                Auto-sync via Calendarific → <code className="font-mono">/holidays.csv</code>
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {eventsData?.year ? `YEAR ${eventsData.year}` : "NOT SYNCED"}
            </Badge>
          </div>

          <CardContent className="flex flex-col gap-4 pt-4">
            <div className="flex flex-col gap-3 rounded-2xl border border-black/10 bg-[#F8F8F4] p-3.5">
              <div>
                <label className="flex items-center gap-1.5 text-[11px] font-bold text-[#111111]">
                  <KeyRound className="size-3.5" /> Calendarific API Key (saved in localStorage)
                </label>
                <Input
                  type="password"
                  value={apiKey}
                  onChange={(e) => handleApiKeyChange(e.target.value)}
                  placeholder="Paste free key from calendarific.com"
                  className="mt-1.5 font-mono text-xs"
                />
              </div>

              <div className="grid grid-cols-1 gap-3 sm:grid-cols-2 sm:items-end">
                <div>
                  <label className="text-[11px] font-bold text-[#111111]">Year</label>
                  <Input
                    type="number"
                    min={2020}
                    max={2040}
                    value={year}
                    onChange={(e) => setYear(Number(e.target.value) || new Date().getFullYear())}
                    className="mt-1 font-mono text-xs"
                  />
                </div>
                <div className="flex h-9 items-center justify-between rounded-xl border border-black/10 bg-white px-3 text-[11px] font-semibold">
                  <span>All observances</span>
                  <Switch checked={includeAll} onCheckedChange={setIncludeAll} />
                </div>
              </div>

              <div className="flex gap-2">
                <Button
                  disabled={!isConnected || syncing}
                  onClick={handleAutoSyncHolidays}
                  className="h-9 flex-1 rounded-xl bg-[#111111] text-xs font-extrabold text-[#C4F041] hover:bg-[#222222]"
                >
                  {syncing ? (
                    <>
                      <Loader2 className="size-3.5 animate-spin" /> Syncing...
                    </>
                  ) : (
                    <>
                      <RefreshCw className="size-3.5" /> Auto-Sync India Holidays
                    </>
                  )}
                </Button>
                <Button
                  variant="outline"
                  disabled={!isConnected}
                  onClick={onRefreshEvents}
                  className="h-9 rounded-xl border-black/15 px-3 text-xs font-bold"
                  title="Reload from ESP32 SPIFFS"
                >
                  <RefreshCw className="size-3.5" />
                </Button>
              </div>
              <p className="text-[10px] text-[#5C5C56]">
                Free tier gives 500 req/month. Updating holidays{" "}
                <b className="text-[#111111]">never modifies</b> your friends&apos; birthdays.
              </p>
            </div>

            <div className="flex items-center justify-between">
              <span className="text-xs font-bold text-[#111111]">
                Synced Holidays ({upcomingHolidays.length})
              </span>
              {eventsData && !eventsData.hasSyncedHolidays && (
                <Badge variant="outline" className="text-[10px]">
                  Not synced yet
                </Badge>
              )}
            </div>

            <div className="flex max-h-72 flex-col gap-1.5 overflow-y-auto pr-1">
              {upcomingHolidays.length === 0 ? (
                <p className="rounded-xl border border-dashed border-black/15 bg-[#F8F8F4] px-4 py-6 text-center text-xs text-[#5C5C56]">
                  {isConnected
                    ? "No synced holidays yet. Add your free Calendarific API key above and click Auto-Sync."
                    : "--"}
                </p>
              ) : (
                upcomingHolidays.map((h, i) => (
                  <div
                    key={`${h.month}-${h.day}-${i}`}
                    className={`flex items-center justify-between gap-2 rounded-xl border px-3 py-2 text-xs ${
                      h.inDays === 0
                        ? "border-[#111111] bg-[#C4F041]/45 font-bold"
                        : "border-black/8 bg-[#F8F8F4]"
                    }`}
                  >
                    <div className="flex items-center gap-2.5 min-w-0">
                      <span className="shrink-0 rounded-lg bg-[#111111] px-2 py-0.5 font-mono text-[10px] font-bold text-[#C4F041]">
                        {formatDayMonth(h.day, h.month)}
                      </span>
                      <span className="truncate font-semibold text-[#111111]">{h.name}</span>
                    </div>
                    <span className="shrink-0 font-mono text-[10px] font-bold text-[#5C5C56]">
                      {h.inDays === 0 ? "TODAY" : `${h.inDays}d`}
                    </span>
                  </div>
                ))
              )}
            </div>
          </CardContent>
        </Card>

        {/* PERMANENT FRIENDS' BIRTHDAYS (TANGERINE ORANGE) */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#FF7A2F] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <Cake className="size-4" /> Friends&apos; Birthdays
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/80">
                Permanent SPIFFS file → <code className="font-mono">/birthdays.csv</code>
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {sortedBirthdays.length} SAVED
            </Badge>
          </div>

          <CardContent className="flex flex-col gap-4 pt-4">
            <form
              onSubmit={handleSubmitBirthday}
              className="flex flex-col gap-2.5 rounded-2xl border border-black/10 bg-[#F8F8F4] p-3.5"
            >
              <div className="grid grid-cols-12 gap-2">
                <div className="col-span-12 sm:col-span-6">
                  <label className="text-[11px] font-bold text-[#111111]">Name</label>
                  <Input
                    value={bName}
                    onChange={(e) => setBName(e.target.value)}
                    placeholder="e.g. Santanu"
                    className="mt-1 text-xs"
                  />
                </div>
                <div className="col-span-6 sm:col-span-3">
                  <label className="text-[11px] font-bold text-[#111111]">Day</label>
                  <Input
                    type="number"
                    min={1}
                    max={31}
                    value={bDay}
                    onChange={(e) => setBDay(e.target.value)}
                    placeholder="17"
                    className="mt-1 font-mono text-xs"
                  />
                </div>
                <div className="col-span-6 sm:col-span-3">
                  <label className="text-[11px] font-bold text-[#111111]">Month</label>
                  <Input
                    type="number"
                    min={1}
                    max={12}
                    value={bMonth}
                    onChange={(e) => setBMonth(e.target.value)}
                    placeholder="2"
                    className="mt-1 font-mono text-xs"
                  />
                </div>
              </div>

              <div className="flex gap-2">
                <Button
                  type="submit"
                  disabled={!isConnected || savingBdays}
                  className="h-9 flex-1 rounded-xl border border-black/15 bg-[#C4F041] text-xs font-extrabold text-[#111111] hover:bg-[#B4E22E]"
                >
                  {savingBdays ? (
                    <Loader2 className="size-3.5 animate-spin" />
                  ) : editingIdx !== null ? (
                    <Check className="size-3.5" />
                  ) : (
                    <Plus className="size-3.5" />
                  )}
                  {editingIdx !== null ? "Update Birthday" : "Add Birthday"}
                </Button>
                {editingIdx !== null && (
                  <Button
                    type="button"
                    variant="outline"
                    onClick={() => {
                      setEditingIdx(null)
                      setBName("")
                      setBDay("")
                      setBMonth("")
                    }}
                    className="h-9 rounded-xl border-black/15 px-3 text-xs font-bold"
                  >
                    Cancel
                  </Button>
                )}
              </div>
            </form>

            <div className="flex max-h-72 flex-col gap-1.5 overflow-y-auto pr-1">
              {sortedBirthdays.length === 0 ? (
                <p className="rounded-xl border border-dashed border-black/15 bg-[#F8F8F4] px-4 py-6 text-center text-xs text-[#5C5C56]">
                  {isConnected
                    ? "No birthdays saved yet. Add your first friend above!"
                    : "--"}
                </p>
              ) : (
                sortedBirthdays.map((b) => (
                  <div
                    key={`${b.origIdx}-${b.name}`}
                    className={`flex items-center justify-between gap-2 rounded-xl border px-3 py-2 text-xs ${
                      b.inDays === 0
                        ? "border-[#111111] bg-[#FFF1A8] font-bold"
                        : "border-black/8 bg-[#F8F8F4]"
                    }`}
                  >
                    <div className="flex items-center gap-2 min-w-0">
                      <span className="shrink-0 rounded-lg bg-[#FF7A2F] px-2 py-0.5 font-mono text-[10px] font-bold text-[#111111]">
                        {formatDayMonth(b.day, b.month)}
                      </span>
                      <span className="truncate font-bold text-[#111111]">{b.name}</span>
                      <span className="hidden shrink-0 font-mono text-[10px] text-[#5C5C56] sm:inline">
                        {b.inDays === 0 ? "TODAY!" : `in ${b.inDays}d`}
                      </span>
                    </div>
                    <div className="flex shrink-0 items-center gap-1">
                      <button
                        type="button"
                        onClick={() => handleEdit(b)}
                        className="rounded-lg border border-black/10 bg-white p-1.5 text-[#111111] hover:bg-[#C4F041]"
                        aria-label={`Edit ${b.name}`}
                      >
                        <Pencil className="size-3" />
                      </button>
                      <button
                        type="button"
                        disabled={savingBdays}
                        onClick={() => handleDelete(b.origIdx, b.name)}
                        className="rounded-lg border border-black/10 bg-white p-1.5 text-[#B0262A] hover:bg-[#E5484D]/15"
                        aria-label={`Delete ${b.name}`}
                      >
                        <Trash2 className="size-3" />
                      </button>
                    </div>
                  </div>
                ))
              )}
            </div>
          </CardContent>
        </Card>
      </div>
    </div>
  )
}
