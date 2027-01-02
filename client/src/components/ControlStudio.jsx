import {
  CalendarDays,
  Droplets,
  Gamepad2,
  Moon,
  Pause,
  Play,
  Power,
  RefreshCw,
  RotateCcw,
  Send,
  Sliders,
  Sparkles,
  Timer,
  Wifi,
  Zap,
} from "lucide-react"
import { Tabs, TabsContent, TabsList, TabsTrigger } from "@/components/ui/tabs"
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card"
import { Button } from "@/components/ui/button"
import { Badge } from "@/components/ui/badge"
import { Switch } from "@/components/ui/switch"
import { Slider } from "@/components/ui/slider"
import { Input } from "@/components/ui/input"
import { Separator } from "@/components/ui/separator"
import { GameMonitor } from "@/components/GameMonitor"
import { HolidaysManager } from "@/components/HolidaysManager"

function formatStopwatch(ms) {
  const totalSec = Math.floor(ms / 1000)
  const mins = String(Math.floor(totalSec / 60)).padStart(2, "0")
  const secs = String(totalSec % 60).padStart(2, "0")
  const hundredths = String(Math.floor((ms % 1000) / 10)).padStart(2, "0")
  return `${mins}:${secs}.${hundredths}`
}

export function ControlStudio({
  espUrl,
  isConnected,
  settings,
  settingsSynced,
  onSettingsChange,
  onSaveDisplay,
  onSaveAdvanced,
  onSleep,
  stopwatch,
  onStopwatchAction,
  onBucketAction,
  gameStatus,
  onGameAction,
  eventsData,
  onSaveHolidaysCsv,
  onSaveBirthdaysCsv,
  onRefreshEvents,
  onToast,
  deviceMode,
  autoPoll,
  onAutoPollChange,
  onOpenConnect,
  onRefresh,
  actionToast,
}) {
  return (
    <div className="rounded-[2rem] border border-black/15 bg-[#EFEFEA] p-3 sm:p-5 loop-shadow-lg">
      {/* Top Studio Bar */}
      <div className="mb-4 flex flex-wrap items-center justify-between gap-3 rounded-2xl border border-black/12 bg-white px-4 py-3">
        <div className="flex flex-wrap items-center gap-2.5">
          <Badge variant={isConnected ? "lime" : "outline"} className="px-3 py-1">
            <span
              className={`size-2 rounded-full ${
                isConnected ? "bg-[#111111]" : "bg-[#FF7A2F]"
              }`}
              style={{ animation: "pulse-dot 1.8s ease-in-out infinite" }}
            />
            {isConnected ? "ESP32 LIVE" : "DISCONNECTED"}
          </Badge>
          <span className="font-mono text-xs font-semibold text-[#111111]">
            {isConnected ? espUrl : "No device connected"}
          </span>
          <Badge variant="outline" className="font-mono text-[10px]">
            MODE: {isConnected ? deviceMode || "--" : "--"}
          </Badge>
        </div>

        <div className="flex flex-wrap items-center gap-2">
          <div className="flex items-center gap-2 rounded-full border border-black/10 bg-[#F5F5F0] px-3 py-1 text-[11px] font-semibold">
            <span>Auto-poll 2s</span>
            <Switch checked={autoPoll} onCheckedChange={onAutoPollChange} />
          </div>
          <Button
            variant="outline"
            size="sm"
            onClick={onRefresh}
            className="h-8 rounded-full border-black/15 px-3 text-xs font-semibold"
          >
            <RefreshCw className="size-3.5" /> Sync
          </Button>
          <Button
            size="sm"
            onClick={onOpenConnect}
            className="h-8 rounded-full bg-[#111111] px-3.5 text-xs font-bold text-[#C4F041] hover:bg-[#222222]"
          >
            <Wifi className="size-3.5" /> {isConnected ? "Wi-Fi Settings" : "Connect IP"}
          </Button>
        </div>
      </div>

      {/* Toast Feedback Banner */}
      {actionToast && (
        <div className="mb-4 flex items-center gap-2 rounded-xl border border-black/12 bg-[#C4F041] px-4 py-2 text-xs font-bold text-[#111111]">
          <Sparkles className="size-3.5 shrink-0" />
          <span>{actionToast}</span>
        </div>
      )}

      {/* Main shadcn Tabs */}
      <Tabs
        defaultValue="display"
        className="w-full"
        onValueChange={(value) => {
          if (value === "holidays" && isConnected && !eventsData) {
            onRefreshEvents?.()
          }
        }}
      >
        <div className="flex flex-wrap items-center justify-between gap-3">
          <TabsList>
            <TabsTrigger value="display">
              <Sliders className="size-3.5" /> Display &amp; Sleep
            </TabsTrigger>
            <TabsTrigger value="tools">
              <Droplets className="size-3.5" /> Stopwatch &amp; Buckets
            </TabsTrigger>
            <TabsTrigger value="game">
              <Gamepad2 className="size-3.5" /> AI Game Mode
            </TabsTrigger>
            <TabsTrigger value="holidays">
              <CalendarDays className="size-3.5" /> Holidays &amp; Birthdays
            </TabsTrigger>
          </TabsList>
          {!isConnected && (
            <span className="font-hand text-lg text-[#5C5C56]">
              connect your ESP32 to stream live data
            </span>
          )}
        </div>

        {/* TAB 1: Display & Sleep */}
        <TabsContent value="display" className="grid gap-4 md:grid-cols-2">
          <Card>
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2">
                  <Power className="size-4" /> Display Modules
                </CardTitle>
                <Badge variant={settingsSynced ? "lime" : "outline"}>
                  {settingsSynced ? "SYNCED" : "/settings"}
                </Badge>
              </div>
              <CardDescription>
                Toggle what scrolls across your MAX7219 matrix and save to EEPROM.
              </CardDescription>
              {isConnected && !settingsSynced && (
                <div className="mt-1.5 rounded-xl border border-[#FF7A2F]/40 bg-[#FFF1A8] px-3 py-2 text-[11px] font-semibold text-[#111111]">
                  Flash updated <code className="font-mono">NTP_clock_2.0.ino</code> to sync all
                  switches from ESP32 EEPROM (<code className="font-mono">/settings</code>).
                </div>
              )}
            </CardHeader>
            <CardContent className="flex flex-col gap-3">
              {[
                { key: "displayPower", label: "Master Display Power", sub: "Shut down LED drivers instantly" },
                { key: "show12h", label: "12-Hour Clock (AM/PM)", sub: "Standard NTP synced view" },
                { key: "show24h", label: "24-Hour Clock", sub: "Military / ISO format" },
                { key: "showDate", label: "Date Banner", sub: "Current day & month ticker" },
                { key: "showWeather", label: "Weather & AQI", sub: "Temp, wind & air quality" },
                { key: "showHoliday", label: "Holiday & Birthdays", sub: "Built-in calendar ticker" },
                { key: "showBuckets", label: "Side Water Buckets", sub: "24h left & 60m right drops" },
              ].map((item) => (
                <div
                  key={item.key}
                  className="flex items-center justify-between gap-3 rounded-xl border border-black/8 bg-[#F8F8F4] px-3.5 py-2.5"
                >
                  <div>
                    <p className="text-xs font-bold text-[#111111]">{item.label}</p>
                    <p className="text-[11px] text-[#5C5C56]">{item.sub}</p>
                  </div>
                  <Switch
                    checked={settings[item.key]}
                    onCheckedChange={(checked) =>
                      onSettingsChange({ ...settings, [item.key]: checked })
                    }
                  />
                </div>
              ))}
              <Button
                onClick={onSaveDisplay}
                className="mt-1 h-10 w-full rounded-xl bg-[#111111] text-xs font-bold text-[#C4F041] hover:bg-[#242424]"
              >
                <Send className="size-3.5" /> Save Display Settings to ESP32
              </Button>
            </CardContent>
          </Card>

          <Card>
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2">
                  <Moon className="size-4" /> Brightness, Text &amp; Deep Sleep
                </CardTitle>
                <Badge variant="orange">/sleep</Badge>
              </div>
              <CardDescription>
                Tune LED intensity, scroll custom messages, or schedule overnight sleep.
              </CardDescription>
            </CardHeader>
            <CardContent className="flex flex-col gap-4">
              {/* Custom text */}
              <div className="flex flex-col gap-2 rounded-xl border border-black/8 bg-[#F8F8F4] p-3.5">
                <div className="flex items-center justify-between">
                  <span className="text-xs font-bold">Custom Scrolling Message</span>
                  <Switch
                    checked={settings.showCustomText}
                    onCheckedChange={(checked) =>
                      onSettingsChange({ ...settings, showCustomText: checked })
                    }
                  />
                </div>
                <Input
                  value={settings.customText}
                  maxLength={60}
                  onChange={(e) =>
                    onSettingsChange({ ...settings, customText: e.target.value })
                  }
                  placeholder="Type text for MAX7219..."
                  className="font-mono text-xs uppercase"
                />
                {settings.showCustomText && gameStatus?.enabled && (
                  <p className="text-[11px] font-semibold text-[#B0262A]">
                    Note: Custom text scrolls in Clock mode — turn off Game Mode to see it.
                  </p>
                )}
              </div>

              {/* Brightness */}
              <div className="flex flex-col gap-2.5 rounded-xl border border-black/8 bg-[#F8F8F4] p-3.5">
                <div className="flex items-center justify-between">
                  <div>
                    <p className="text-xs font-bold">Auto Night Brightness</p>
                    <p className="text-[11px] text-[#5C5C56]">Dims 6 PM – 9 AM automatically</p>
                  </div>
                  <Switch
                    checked={settings.autoBrightness}
                    onCheckedChange={(checked) =>
                      onSettingsChange({ ...settings, autoBrightness: checked })
                    }
                  />
                </div>
                <Separator />
                <div className={settings.autoBrightness ? "opacity-50" : ""}>
                  <div className="mb-1.5 flex items-center justify-between text-xs font-semibold">
                    <span>Manual Intensity</span>
                    <span className="font-mono font-bold text-[#111111]">
                      {settings.manualBrightness} / 15
                    </span>
                  </div>
                  <Slider
                    min={0}
                    max={15}
                    step={1}
                    disabled={settings.autoBrightness}
                    value={[settings.manualBrightness]}
                    onValueChange={(val) => {
                      const v = Array.isArray(val) ? val[0] : val
                      onSettingsChange({ ...settings, manualBrightness: v })
                    }}
                  />
                  {settings.autoBrightness && (
                    <p className="mt-1 text-[10px] text-[#5C5C56]">
                      Turn off Auto Night Brightness to adjust manually.
                    </p>
                  )}
                </div>
              </div>

              {/* Deep sleep schedule */}
              <div className="flex flex-col gap-3 rounded-xl border border-black/8 bg-[#F8F8F4] p-3.5">
                <div className="flex items-center justify-between">
                  <div>
                    <p className="text-xs font-bold">Overnight Deep Sleep</p>
                    <p className="text-[11px] text-[#5C5C56]">Auto wake via RTC timer</p>
                  </div>
                  <Switch
                    checked={settings.enableDeepSleep}
                    onCheckedChange={(checked) =>
                      onSettingsChange({ ...settings, enableDeepSleep: checked })
                    }
                  />
                </div>
                <div className="grid grid-cols-2 gap-3">
                  <div>
                    <label className="text-[11px] font-semibold text-[#5C5C56]">
                      Sleep Hour (0–23)
                    </label>
                    <Input
                      type="number"
                      min={0}
                      max={23}
                      value={settings.deepSleepStart}
                      onChange={(e) =>
                        onSettingsChange({
                          ...settings,
                          deepSleepStart: Math.max(0, Math.min(23, Number(e.target.value) || 0)),
                        })
                      }
                      className="mt-1 font-mono text-xs"
                    />
                  </div>
                  <div>
                    <label className="text-[11px] font-semibold text-[#5C5C56]">
                      Wake Hour (0–23)
                    </label>
                    <Input
                      type="number"
                      min={0}
                      max={23}
                      value={settings.deepSleepEnd}
                      onChange={(e) =>
                        onSettingsChange({
                          ...settings,
                          deepSleepEnd: Math.max(0, Math.min(23, Number(e.target.value) || 0)),
                        })
                      }
                      className="mt-1 font-mono text-xs"
                    />
                  </div>
                </div>
                <div className="flex flex-wrap gap-2">
                  <Button
                    variant="outline"
                    size="sm"
                    disabled={!isConnected}
                    onClick={() => {
                      if (window.confirm("Put ESP32 into hardware Deep Sleep for 1 hour? Wi-Fi turns off until wake.")) {
                        onSleep({ hours: 1 })
                      }
                    }}
                    className="h-8 flex-1 rounded-xl border-black/15 text-[11px] font-bold"
                  >
                    Sleep 1h
                  </Button>
                  <Button
                    variant="outline"
                    size="sm"
                    disabled={!isConnected}
                    onClick={() => {
                      if (window.confirm(`Put ESP32 into hardware Deep Sleep until ${settings.deepSleepEnd}:00? Wi-Fi turns off until wake.`)) {
                        onSleep({ untilMorning: true })
                      }
                    }}
                    className="h-8 flex-1 rounded-xl border-black/15 text-[11px] font-bold"
                  >
                    Sleep Until {settings.deepSleepEnd}:00
                  </Button>
                </div>
              </div>

              <Button
                disabled={!isConnected}
                onClick={onSaveAdvanced}
                className="h-10 w-full rounded-xl bg-[#C4F041] border border-black/15 text-xs font-bold text-[#111111] hover:bg-[#B4E22E]"
              >
                <Zap className="size-3.5" /> Apply Advanced Settings
              </Button>
            </CardContent>
          </Card>
        </TabsContent>

        {/* TAB 2: Stopwatch & Buckets */}
        <TabsContent value="tools" className="grid gap-4 md:grid-cols-2">
          <Card className="bg-white">
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2">
                  <Timer className="size-4" /> Matrix Stopwatch
                </CardTitle>
                <Badge variant={stopwatch.active ? "lime" : "secondary"}>
                  {stopwatch.active ? "RUNNING" : "PAUSED"}
                </Badge>
              </div>
              <CardDescription>
                Synced directly to <code className="font-mono">/stopwatch</code> on your ESP32.
              </CardDescription>
            </CardHeader>
            <CardContent className="flex flex-col gap-4">
              <div className="rounded-2xl border border-black/12 bg-[#111111] px-3 py-5 text-center sm:px-5 sm:py-6">
                <p className="font-mono text-3xl sm:text-5xl font-bold tracking-wider text-[#C4F041]">
                  {formatStopwatch(stopwatch.elapsed)}
                </p>
                <p className="mt-2 font-mono text-[10px] tracking-widest text-white/50 uppercase">
                  MINUTES : SECONDS . HUNDREDTHS
                </p>
              </div>

              <div className="grid grid-cols-3 gap-2">
                <Button
                  onClick={() => onStopwatchAction("start")}
                  className="h-10 rounded-xl bg-[#C4F041] border border-black/15 text-xs font-bold text-[#111111] hover:bg-[#B4E22E]"
                >
                  <Play className="size-3.5" /> Start
                </Button>
                <Button
                  variant="outline"
                  onClick={() => onStopwatchAction("stop")}
                  className="h-10 rounded-xl border-black/15 text-xs font-bold"
                >
                  <Pause className="size-3.5" /> Stop
                </Button>
                <Button
                  variant="outline"
                  onClick={() => onStopwatchAction("reset")}
                  className="h-10 rounded-xl border-black/15 text-xs font-bold"
                >
                  <RotateCcw className="size-3.5" /> Reset
                </Button>
              </div>

              <div className="flex items-center justify-between rounded-xl border border-black/10 bg-[#F8F8F4] px-3.5 py-2.5">
                <div>
                  <p className="text-xs font-bold">Show on LED Matrix</p>
                  <p className="text-[11px] text-[#5C5C56]">Overrides clock panels while ON</p>
                </div>
                <Switch
                  checked={stopwatch.show}
                  onCheckedChange={(checked) =>
                    onStopwatchAction("toggle_show", checked)
                  }
                />
              </div>
            </CardContent>
          </Card>

          <Card className="bg-white">
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2">
                  <Droplets className="size-4 text-[#4F8CFF]" /> Water Bucket Physics
                </CardTitle>
                <Badge variant="blue">/buckets</Badge>
              </div>
              <CardDescription>
                Side-panel 24h &amp; 60m sand/water droplet animations with collision &amp; drain tests.
              </CardDescription>
            </CardHeader>
            <CardContent className="flex flex-col gap-3">
              <div className="flex items-center justify-between rounded-xl border border-black/10 bg-[#F8F8F4] px-3.5 py-2.5">
                <div>
                  <p className="text-xs font-bold">Enable Water Buckets</p>
                  <p className="text-[11px] text-[#5C5C56]">Auto-pauses AI Game when turned ON</p>
                </div>
                <Switch
                  checked={settings.showBuckets}
                  onCheckedChange={(checked) =>
                    onBucketAction({ show: checked })
                  }
                />
              </div>

              {[
                { side: "left", title: "Left Bucket (24 Hours)", badge: "bg-[#4F8CFF]" },
                { side: "right", title: "Right Bucket (60 Mins)", badge: "bg-[#9DB89A]" },
                { side: "both", title: "Both Buckets Sync", badge: "bg-[#FF7A2F]" },
              ].map((row) => (
                <div
                  key={row.side}
                  className="rounded-xl border border-black/10 bg-[#F8F8F4] p-3"
                >
                  <div className="mb-2 flex items-center gap-2">
                    <span className={`size-2.5 rounded-full ${row.badge}`} />
                    <span className="text-xs font-bold">{row.title}</span>
                  </div>
                  <div className="grid grid-cols-3 gap-2">
                    <Button
                      variant="outline"
                      size="sm"
                      onClick={() => onBucketAction({ action: "drop", side: row.side })}
                      className="h-8 rounded-lg border-black/15 text-[11px] font-bold"
                    >
                      Drop
                    </Button>
                    <Button
                      variant="outline"
                      size="sm"
                      onClick={() => onBucketAction({ action: "collide", side: row.side })}
                      className="h-8 rounded-lg border-black/15 text-[11px] font-bold"
                    >
                      Collide
                    </Button>
                    <Button
                      variant="outline"
                      size="sm"
                      onClick={() => onBucketAction({ action: "drain", side: row.side })}
                      className="h-8 rounded-lg border-black/15 text-[11px] font-bold"
                    >
                      Drain
                    </Button>
                  </div>
                </div>
              ))}
            </CardContent>
          </Card>
        </TabsContent>

        {/* TAB 3: AI Game Mode (100% of /game/status real-time data) */}
        <TabsContent value="game">
          <GameMonitor
            gameStatus={gameStatus}
            isConnected={isConnected}
            onGameAction={onGameAction}
            onOpenConnect={onOpenConnect}
          />
        </TabsContent>

        {/* TAB 4: Holidays & Birthdays (SPIFFS dynamic sync) */}
        <TabsContent value="holidays">
          <HolidaysManager
            isConnected={isConnected}
            eventsData={eventsData}
            onSaveHolidaysCsv={onSaveHolidaysCsv}
            onSaveBirthdaysCsv={onSaveBirthdaysCsv}
            onRefreshEvents={onRefreshEvents}
            onOpenConnect={onOpenConnect}
            onToast={onToast}
          />
        </TabsContent>
      </Tabs>
    </div>
  )
}
