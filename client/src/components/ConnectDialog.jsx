import { useState } from "react"
import { Wifi, WifiOff, CheckCircle2, AlertCircle, Loader2, Radio, Trash2 } from "lucide-react"
import {
  Dialog,
  DialogContent,
  DialogDescription,
  DialogHeader,
  DialogTitle,
} from "@/components/ui/dialog"
import { Button } from "@/components/ui/button"
import { Input } from "@/components/ui/input"
import { Badge } from "@/components/ui/badge"
import { normalizeBaseUrl } from "@/lib/esp32Api"

export function ConnectDialog({
  open,
  onOpenChange,
  espUrl,
  isConnected,
  lastError,
  connecting,
  onConnect,
  onDisconnect,
  onForgetIp,
}) {
  const [draftUrl, setDraftUrl] = useState(espUrl)
  const [prevOpen, setPrevOpen] = useState(open)

  if (open !== prevOpen) {
    setPrevOpen(open)
    if (open) setDraftUrl(espUrl)
  }

  const handleSubmit = (e) => {
    e.preventDefault()
    const clean = normalizeBaseUrl(draftUrl)
    if (!clean) return
    onConnect(clean)
  }

  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent className="grid-paper-fine">
        <DialogHeader>
          <div className="mb-1 flex items-center gap-2">
            <Badge variant={isConnected ? "lime" : "secondary"}>
              {isConnected ? (
                <>
                  <Wifi className="size-3" /> Connected Live
                </>
              ) : (
                <>
                  <WifiOff className="size-3" /> Disconnected
                </>
              )}
            </Badge>
          </div>
          <DialogTitle>Connect to your ESP32 Clock</DialogTitle>
          <DialogDescription>
            Enter the local IP address displayed on your 64×8 MAX7219 matrix when your
            ESP32-C3 joins Wi-Fi (e.g.{" "}
            <code className="font-mono text-[#111111]">192.168.x.x</code>).
          </DialogDescription>
        </DialogHeader>

        <form onSubmit={handleSubmit} className="mt-4 flex flex-col gap-4">
          <div className="flex flex-col gap-1.5">
            <label htmlFor="esp-url-input" className="text-xs font-bold text-[#111111]">
              ESP32 Local Address
            </label>
            <div className="flex flex-col gap-2 sm:flex-row">
              <Input
                id="esp-url-input"
                value={draftUrl}
                onChange={(e) => setDraftUrl(e.target.value)}
                placeholder="http://192.168.x.x"
                className="font-mono text-xs"
              />
              <Button
                type="submit"
                disabled={connecting}
                className="h-9 rounded-xl bg-[#C4F041] px-4 text-xs font-bold text-[#111111] border border-black/15 hover:bg-[#B4E22E]"
              >
                {connecting ? (
                  <>
                    <Loader2 className="size-3.5 animate-spin" /> Pinging
                  </>
                ) : (
                  <>
                    <Radio className="size-3.5" /> Connect
                  </>
                )}
              </Button>
            </div>
            <p className="text-[11px] text-[#5C5C56]">
              Saved automatically in browser <code className="font-mono text-[#111111]">localStorage</code> so
              the site reconnects on reload.
            </p>
          </div>

          {isConnected && (
            <div className="flex items-start gap-2.5 rounded-xl border border-black/12 bg-[#C4F041]/25 p-3 text-xs text-[#111111]">
              <CheckCircle2 className="mt-0.5 size-4 shrink-0 text-[#111111]" />
              <div>
                <p className="font-bold">Live link established</p>
                <p className="font-mono text-[11px] text-[#111111]/75">{espUrl}/game/status</p>
              </div>
            </div>
          )}

          {lastError && !isConnected && (
            <div className="flex items-start gap-2.5 rounded-xl border border-[#E5484D]/30 bg-[#E5484D]/10 p-3 text-xs text-[#111111]">
              <AlertCircle className="mt-0.5 size-4 shrink-0 text-[#E5484D]" />
              <div>
                <p className="font-bold text-[#B0262A]">Couldn&apos;t reach ESP32</p>
                <p className="text-[11px] text-[#5C5C56] leading-relaxed">{lastError}</p>
              </div>
            </div>
          )}

          <div className="flex flex-wrap items-center justify-between gap-2 pt-1">
            <div className="flex flex-wrap items-center gap-2">
              {isConnected && (
                <Button
                  type="button"
                  variant="outline"
                  onClick={onDisconnect}
                  className="h-9 rounded-xl border-black/15 px-3.5 text-xs font-semibold"
                >
                  <WifiOff className="size-3.5" /> Disconnect
                </Button>
              )}
              {espUrl && (
                <Button
                  type="button"
                  variant="outline"
                  onClick={onForgetIp}
                  className="h-9 rounded-xl border-black/15 px-3 text-xs font-semibold text-[#B0262A] hover:bg-[#E5484D]/10"
                >
                  <Trash2 className="size-3.5" /> Forget IP
                </Button>
              )}
            </div>
            <Button
              type="button"
              variant="ghost"
              onClick={() => onOpenChange(false)}
              className="h-9 rounded-xl px-4 text-xs font-semibold"
            >
              Close
            </Button>
          </div>
        </form>
      </DialogContent>
    </Dialog>
  )
}
