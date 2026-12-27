import { useState } from "react"
import {
  Atom,
  BrainCircuit,
  Database,
  Gamepad2,
  Gauge,
  RotateCcw,
  Sparkles,
  Wifi,
  WifiOff,
  Zap,
} from "lucide-react"
import { Badge } from "@/components/ui/badge"
import { Button } from "@/components/ui/button"
import { Card, CardContent, CardDescription, CardHeader, CardTitle } from "@/components/ui/card"
import { Switch } from "@/components/ui/switch"

function hasVal(v) {
  return v !== null && v !== undefined && v !== ""
}

function fmtNum(val, digits = 0) {
  if (!hasVal(val)) return "--"
  const n = Number(val)
  if (!Number.isFinite(n)) return "--"
  return digits > 0 ? n.toFixed(digits) : Math.round(n).toLocaleString()
}

function fmtUnit(val, unit, digits = 0) {
  const s = fmtNum(val, digits)
  return s === "--" ? "--" : `${s}${unit}`
}

function formatStageTime(totalSec) {
  if (!hasVal(totalSec)) return "--"
  const s = Math.max(0, Math.floor(Number(totalSec) || 0))
  const h = Math.floor(s / 3600)
  const m = Math.floor((s % 3600) / 60)
  const sec = s % 60
  if (h > 0) {
    return `${String(h).padStart(2, "0")}:${String(m).padStart(2, "0")}:${String(sec).padStart(2, "0")}`
  }
  return `${String(m).padStart(2, "0")}:${String(sec).padStart(2, "0")}`
}

function MeterRow({ label, pct, barClass = "bg-[#C4F041]", rightText }) {
  const valid = hasVal(pct) && Number.isFinite(Number(pct))
  const clamped = valid ? Math.max(0, Math.min(100, Number(pct))) : 0
  return (
    <div className="flex flex-col gap-1">
      <div className="flex items-center justify-between text-[11px] font-bold">
        <span className="text-[#5C5C56]">{label}</span>
        <span className="font-mono text-[#111111]">
          {rightText ?? (valid ? `${Math.round(clamped)}%` : "--")}
        </span>
      </div>
      <div className="h-2.5 w-full overflow-hidden rounded-full border border-black/10 bg-[#ECECE5]">
        <div
          className={`h-full rounded-full transition-all duration-300 ${barClass}`}
          style={{ width: `${clamped}%` }}
        />
      </div>
    </div>
  )
}

function KV({ label, value, valueClass = "text-[#111111]" }) {
  return (
    <div className="flex min-w-0 items-center justify-between gap-2 rounded-xl border border-black/8 bg-[#F8F8F4] px-2.5 py-2 text-[11px] sm:px-3">
      <span className="shrink-0 font-semibold text-[#5C5C56]">{label}</span>
      <span className={`min-w-0 truncate font-mono font-bold text-right ${valueClass}`}>{value}</span>
    </div>
  )
}

function StatTile({ label, value, sub, bg = "bg-[#F8F8F4]" }) {
  return (
    <div className={`min-w-0 rounded-2xl border border-black/12 ${bg} p-2.5 text-center sm:p-3`}>
      <p className="text-[9.5px] sm:text-[10px] font-bold tracking-wider text-[#111111]/65 uppercase">
        {label}
      </p>
      <p className="mt-0.5 truncate font-mono text-base sm:text-xl font-extrabold leading-tight text-[#111111]">
        {value}
      </p>
      {sub ? <p className="mt-0.5 truncate font-mono text-[10px] text-[#111111]/60">{sub}</p> : null}
    </div>
  )
}

export function GameMonitor({
  gameStatus,
  isConnected,
  onGameAction,
  onOpenConnect,
}) {
  const [training, setTraining] = useState(false)

  const d = gameStatus || {}
  const live = isConnected && Boolean(gameStatus)

  const handleTrain = async () => {
    setTraining(true)
    try {
      await onGameAction({ train: 25 })
    } finally {
      setTraining(false)
    }
  }

  const handleResetAI = () => {
    if (
      !window.confirm(
        "Reset the AI brain to Level 1 (0 episodes) AND clear all game snapshots from MongoDB?"
      )
    ) {
      return
    }
    onGameAction({ resetAi: true })
  }

  const stateShort = hasVal(d.state) ? String(d.state).replace(/^GAME_/, "") : "--"

  return (
    <div className="flex flex-col gap-4">
      {/* Offline Banner — zero hardcoded fake numbers */}
      {!live && (
        <div className="flex flex-wrap items-center justify-between gap-3 rounded-2xl border border-black/14 bg-[#FFF1A8] px-4 py-3 text-xs font-bold text-[#111111]">
          <div className="flex items-center gap-2">
            <WifiOff className="size-4 shrink-0" />
            <span>
              {isConnected
                ? "Waiting for live /game/status payload from your ESP32..."
                : "Not connected — connect your ESP32 over Wi-Fi to stream real-time game telemetry."}
            </span>
          </div>
          {!isConnected && (
            <Button
              size="sm"
              onClick={onOpenConnect}
              className="h-8 rounded-full border border-black/15 bg-[#111111] px-4 text-xs font-bold text-[#C4F041] hover:bg-[#222222]"
            >
              <Wifi className="size-3.5" /> Connect ESP32
            </Button>
          )}
        </div>
      )}

      {/* MAIN CONTROL & 8-STAT OVERVIEW CARD (Loopsii light theme) */}
      <Card className="bg-white">
        <CardHeader className="pb-3">
          <div className="flex flex-wrap items-center justify-between gap-3">
            <div>
              <CardTitle className="flex flex-wrap items-center gap-2 text-lg">
                <span className="flex size-8 items-center justify-center rounded-xl border border-black/12 bg-[#C4F041]">
                  <Gamepad2 className="size-4 text-[#111111]" />
                </span>
                Ball Balancing Game
                <Badge variant={live && d.enabled ? "lime" : "secondary"}>
                  {live ? (d.enabled ? "GAME ON" : "STANDBY") : "OFFLINE"}
                </Badge>
                {live && d.enabled && (
                  <Badge variant="outline" className="font-mono text-[10px]">
                    350ms LIVE
                  </Badge>
                )}
              </CardTitle>
              <CardDescription className="mt-1">
                Panels 0–1 run the Pure Tri-Agent RL arena; auto-closes side water drops while
                clock stays on Panels 2–7.
              </CardDescription>
            </div>
            <div className="flex items-center gap-2.5 rounded-full border border-black/12 bg-[#F5F5F0] px-3.5 py-1.5">
              <span className="text-xs font-bold">Game Mode</span>
              <Switch
                disabled={!isConnected}
                checked={Boolean(live && d.enabled)}
                onCheckedChange={(checked) => onGameAction({ mode: checked })}
              />
            </div>
          </div>

          <div className="mt-2 flex flex-wrap items-center justify-between gap-2 rounded-xl border border-black/10 bg-[#F8F8F4] px-3 py-2 font-mono text-[11px]">
            <span>
              Mode:{" "}
              <b className="text-[#111111]">
                {live ? (d.pureRL ? "Pure Tri-Agent RL" : d.aiMode || "--") : "--"}
              </b>
              {live && hasVal(d.nnParams) ? ` (${d.nnParams}w)` : ""}
            </span>
            <span className="text-[#5C5C56]">
              Tray: <b className="text-[#111111]">{fmtUnit(d.paddleW, "px")}</b> • A2:{" "}
              <b className="text-[#111111]">{hasVal(d.metaAct) ? d.metaAct : "--"}</b> • A3:{" "}
              <b className="text-[#111111]">{hasVal(d.spdAct) ? d.spdAct : "--"}</b>
            </span>
          </div>
        </CardHeader>

        <CardContent className="flex flex-col gap-4">
          <div className="grid grid-cols-2 gap-2.5 sm:grid-cols-4">
            <StatTile label="Level" value={fmtNum(d.level)} bg="bg-[#4F8CFF]/15" />
            <StatTile
              label="Balls"
              value={hasVal(d.balls) ? `${d.balls}/3` : "--"}
              bg="bg-[#FF7A2F]/15"
            />
            <StatTile
              label="Score"
              value={hasVal(d.score) && hasVal(d.target) ? `${d.score}/${d.target}` : "--"}
              sub={hasVal(d.totalRun) ? `Total: ${fmtNum(d.totalRun)}` : undefined}
              bg="bg-[#C4F041]"
            />
            <StatTile
              label="Speed"
              value={fmtUnit(d.speed, "×", 2)}
              bg="bg-[#9DB89A]/35"
            />
            <StatTile label="State" value={stateShort} bg="bg-[#F8F8F4]" />
            <StatTile
              label="EP / Wins"
              value={
                hasVal(d.ep) && hasVal(d.aiWins)
                  ? `${fmtNum(d.ep)} / ${fmtNum(d.aiWins)}`
                  : "--"
              }
              bg="bg-[#F8F8F4]"
            />
            <StatTile
              label="ε / Brain"
              value={
                hasVal(d.eps) && hasVal(d.knowledge)
                  ? `${fmtNum(d.eps, 2)} / ${d.knowledge}%`
                  : "--"
              }
              bg="bg-[#F8F8F4]"
            />
            <StatTile label="Best" value={fmtNum(d.best)} bg="bg-[#FFF1A8]" />
          </div>

          <div className="grid gap-2 sm:grid-cols-3">
            <Button
              disabled={!isConnected || training}
              onClick={handleTrain}
              className="h-10 rounded-xl border border-black/15 bg-[#FFF1A8] text-xs font-extrabold text-[#111111] hover:bg-[#FCE87D]"
            >
              <Zap className="size-3.5" /> {training ? "Training..." : "Train +25 Ep"}
            </Button>
            <Button
              variant="outline"
              disabled={!isConnected}
              onClick={handleResetAI}
              className="h-10 rounded-xl border-black/15 text-xs font-bold text-[#B0262A] hover:bg-[#E5484D]/10"
            >
              <RotateCcw className="size-3.5" /> Learn From 0
            </Button>
            <Button
              disabled={!isConnected}
              onClick={() => onGameAction({ action: "restart" })}
              className="h-10 rounded-xl bg-[#111111] text-xs font-extrabold text-[#C4F041] hover:bg-[#222222]"
            >
              <Sparkles className="size-3.5" /> Restart Game
            </Button>
          </div>
        </CardContent>
      </Card>

      {/* TRI-AGENT & REAL-WORLD PHYSICS GRID (100% Loopsii light card palette) */}
      <div className="grid gap-4 lg:grid-cols-2">
        {/* AGENT 1: NEURAL PLAYER */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#C4F041] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <BrainCircuit className="size-4" /> Agent 1 • Neural Player
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/75">
                TinyNNAgent{hasVal(d.nnParams) ? ` (12→20→5 • ${d.nnParams} w)` : ""}
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {hasVal(d.trayAction) ? d.trayAction : "--"}
            </Badge>
          </div>
          <CardContent className="flex flex-col gap-3.5 pt-4">
            <div className="flex flex-col gap-2.5">
              <MeterRow label="Maturity" pct={d.knowledge} barClass="bg-[#111111]" />
              <MeterRow label="Replay" pct={d.coverage} barClass="bg-[#4F8CFF]" />
              <MeterRow label="Actions" pct={d.uniformity} barClass="bg-[#C4F041]" />
            </div>

            <div className="grid gap-1.5 sm:grid-cols-2">
              <KV
                label="Target Ball"
                value={
                  hasVal(d.urgentBall) && hasVal(d.balls)
                    ? `#${d.urgentBall} of ${d.balls}`
                    : "--"
                }
              />
              <KV label="Decision" value={fmtUnit(d.decisionMs, " ms")} />
              <KV label="LR (α)" value={fmtNum(d.alpha, 4)} />
              <KV label="Gamma (γ)" value={fmtNum(d.gamma, 2)} />
              <KV label="Epsilon (ε)" value={fmtNum(d.eps, 3)} />
              <KV label="NN Steps" value={fmtNum(d.nnSteps)} />
              <KV label="TD Loss" value={fmtNum(d.nnLoss, 2)} />
              <KV label="Episodes" value={fmtNum(d.ep)} />
              <KV
                label="Wins (Rate)"
                value={
                  hasVal(d.aiWins) && hasVal(d.winRate)
                    ? `${fmtNum(d.aiWins)} (${d.winRate}%)`
                    : "--"
                }
              />
              <KV label="Catches" value={fmtNum(d.totalCatches)} />
              <KV label="Avg Reward" value={fmtNum(d.avgR, 1)} />
              <KV label="Last Ep R" value={fmtNum(d.lastEpR, 1)} />
              <KV label="Win Streak" value={fmtNum(d.winStreak)} />
              <KV label="Stagnation" value={fmtUnit(d.stagnation, " ep")} />
            </div>
          </CardContent>
        </Card>

        {/* AGENT 2: ARENA & PHYSICS */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#4F8CFF] px-5 py-3.5 text-white">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide uppercase">
                <Sparkles className="size-4" /> Agent 2 • Arena &amp; Physics
              </h4>
              <p className="text-[11px] font-medium text-white/85">
                MetaQLearningAgent • Every 5 Ep
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {hasVal(d.metaAct) ? d.metaAct : "--"}
            </Badge>
          </div>
          <CardContent className="flex flex-col gap-3.5 pt-4">
            <div className="flex flex-col gap-2.5">
              <MeterRow label="Q-Cover" pct={d.metaCov} barClass="bg-[#4F8CFF]" />
            </div>

            <div className="grid gap-1.5 sm:grid-cols-2">
              <KV label="Decisions" value={fmtNum(d.metaEp)} />
              <KV label="Epsilon (ε)" value={fmtNum(d.metaEps, 3)} />
              <KV label="Avg Reward" value={fmtNum(d.metaAvgR, 1)} />
              <KV label="Fitness" value={fmtNum(d.fitness, 1)} />
              <KV label="Ball Count" value={hasVal(d.balls) ? `${d.balls} / 3` : "--"} />
              <KV label="Level" value={fmtNum(d.level)} />
              <KV
                label="Tray Width"
                value={
                  hasVal(d.paddleW) && hasVal(d.minTrayW) && hasVal(d.maxTrayW)
                    ? `${d.paddleW} (${d.minTrayW}–${d.maxTrayW})`
                    : fmtNum(d.paddleW)
                }
              />
              <KV label="Tray Tight" value={fmtUnit(d.trayTight, "%")} />
            </div>
          </CardContent>
        </Card>

        {/* AGENT 3: SPEED CONTROLLER */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#9DB89A] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <Gauge className="size-4" /> Agent 3 • Speed Controller
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/75">
                SpeedQLearningAgent • 20ms Mult / 3 Ep Macro
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {hasVal(d.spdFastAct) ? d.spdFastAct : "--"}
            </Badge>
          </div>
          <CardContent className="flex flex-col gap-3.5 pt-4">
            <div className="flex flex-col gap-2.5">
              <MeterRow label="20ms Q" pct={d.spdFastCov} barClass="bg-[#111111]" />
              <MeterRow label="Macro Q" pct={d.spdCov} barClass="bg-[#9DB89A]" />
            </div>

            <div className="grid gap-1.5 sm:grid-cols-2">
              <KV label="20ms Dec" value={fmtNum(d.spdFastEp)} />
              <KV label="20ms ε" value={fmtNum(d.spdFastEps, 3)} />
              <KV label="20ms Avg R" value={fmtNum(d.spdFastAvgR, 2)} />
              <KV label="Cadence" value={fmtUnit(d.spdMs, " ms")} />
              <KV label="Macro Act" value={hasVal(d.spdAct) ? d.spdAct : "--"} />
              <KV label="Macro Dec" value={fmtNum(d.spdEp)} />
              <KV label="Macro ε" value={fmtNum(d.spdEps, 3)} />
              <KV label="Macro Avg R" value={fmtNum(d.spdAvgR, 1)} />
              <KV label="Game Speed" value={fmtUnit(d.speed, "×", 2)} />
              <KV label="Speed Mult" value={fmtUnit(d.trayGear, "×", 2)} />
              <KV label="Base Tray" value={fmtUnit(d.paddleSpeed, " c/s", 1)} />
              <KV label="Eff. Tray" value={fmtUnit(d.trayEffSpd, " c/s", 1)} />
              <KV label="Max Speed" value={fmtUnit(d.maxSpeed, "×", 2)} />
              <KV label="Best 3-Ball" value={fmtUnit(d.best3Spd, "×", 2)} />
            </div>
          </CardContent>
        </Card>

        {/* REAL-WORLD PHYSICS */}
        <Card className="bg-white overflow-hidden">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#FF7A2F] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <Atom className="size-4" /> Real-World Physics
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/80">
                Rigid-Sphere • Spin &amp; Friction
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {fmtUnit(d.gravity, " m/s²", 2)}
            </Badge>
          </div>
          <CardContent className="pt-4">
            <div className="grid gap-1.5 sm:grid-cols-2">
              <KV label="Ball Pos" value={
                hasVal(d.ballX) && hasVal(d.ballY)
                  ? `${fmtNum(d.ballX, 1)}, ${fmtNum(d.ballY, 1)}`
                  : "--"
              } />
              <KV label="Ball Vel" value={
                hasVal(d.ballVx) && hasVal(d.ballVy)
                  ? `${fmtNum(d.ballVx, 1)}, ${fmtNum(d.ballVy, 1)}`
                  : "--"
              } />
              <KV label="Ball Spin ω" value={fmtUnit(d.ballOmega, " r/s", 1)} />
              <KV label="Tray Vel" value={fmtUnit(d.paddleVx, " c/s", 1)} />
              <KV label="Init Vx" value={fmtUnit(d.baseSpeed, " c/s", 1)} />
              <KV label="Init Vy" value={fmtUnit(d.initVy, " r/s", 1)} />
              <KV label="Wall Rest. e" value={fmtNum(d.wallDamp, 3)} />
              <KV label="Tray Rest. e" value={fmtNum(d.paddleRest, 2)} />
              <KV label="Ball Rest. e" value={fmtNum(d.ballRest, 2)} />
              <KV label="Tray Fric μ" value={fmtNum(d.paddleFric, 2)} />
              <KV label="Wall Fric μ" value={fmtNum(d.wallFric, 2)} />
              <KV label="Blend (AI)" value={fmtUnit(d.reboundBlend, "%")} />
            </div>
          </CardContent>
        </Card>

        {/* SESSION & MEMORY */}
        <Card className="bg-white overflow-hidden lg:col-span-2">
          <div className="flex items-center justify-between border-b border-black/10 bg-[#FFF1A8] px-5 py-3.5">
            <div>
              <h4 className="flex items-center gap-1.5 text-xs font-extrabold tracking-wide text-[#111111] uppercase">
                <Database className="size-4" /> Session &amp; Memory
              </h4>
              <p className="text-[11px] font-medium text-[#111111]/75">
                {hasVal(d.aiDecision) ? d.aiDecision : "Waiting for ESP32"}
              </p>
            </div>
            <Badge variant="dark" className="font-mono text-[10px]">
              {hasVal(d.state) ? d.state : "--"}
            </Badge>
          </div>
          <CardContent className="pt-4">
            <div className="grid gap-1.5 sm:grid-cols-2 lg:grid-cols-3">
              <KV
                label="Round Goal"
                value={hasVal(d.score) && hasVal(d.target) ? `${d.score} / ${d.target}` : "--"}
              />
              <KV label="Run Total" value={fmtNum(d.totalRun)} />
              <KV label="Best Score" value={fmtNum(d.best)} />
              <KV
                label="1B Win Rate"
                value={
                  hasVal(d.wr1B) && hasVal(d.ep1B)
                    ? `${d.wr1B}% (${fmtNum(d.ep1B)})`
                    : "--"
                }
              />
              <KV
                label="2B Win Rate"
                value={
                  hasVal(d.wr2B) && hasVal(d.ep2B)
                    ? `${d.wr2B}% (${fmtNum(d.ep2B)})`
                    : "--"
                }
              />
              <KV
                label="3B Win Rate"
                value={
                  hasVal(d.wr3B) && hasVal(d.ep3B)
                    ? `${d.wr3B}% (${fmtNum(d.ep3B)})`
                    : "--"
                }
              />
              <KV
                label="Mode"
                value={
                  live ? (d.examMode ? "EXAM (Greedy)" : "TRAIN (Explore)") : "--"
                }
              />
              <KV label="Stage Time" value={formatStageTime(d.stageSec)} />
              <KV label="Stage Ep" value={fmtNum(d.stageEp)} />
              <div className="sm:col-span-2 lg:col-span-3">
                <KV
                  label="SPIFFS Save"
                  value={
                    hasVal(d.saveBytes)
                      ? `${d.saveBytes} B${d.saved ? " (restored)" : ""}`
                      : "--"
                  }
                />
              </div>
            </div>
          </CardContent>
        </Card>
      </div>
    </div>
  )
}
