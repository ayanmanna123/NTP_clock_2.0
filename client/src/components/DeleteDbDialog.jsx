import { useState } from "react"
import { AlertCircle, Eye, EyeOff, Loader2, Lock, Trash2 } from "lucide-react"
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

export function DeleteDbDialog({
  open,
  onOpenChange,
  reason = "manual",
  deleting = false,
  error = "",
  onConfirm,
}) {
  const [password, setPassword] = useState("")
  const [showPass, setShowPass] = useState(false)
  const [prevOpen, setPrevOpen] = useState(open)

  if (open !== prevOpen) {
    setPrevOpen(open)
    if (!open) {
      setPassword("")
      setShowPass(false)
    }
  }

  const handleSubmit = (e) => {
    e.preventDefault()
    if (!password.trim() || deleting) return
    onConfirm(password)
  }

  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent className="grid-paper-fine">
        <DialogHeader>
          <div className="mb-1 flex items-center gap-2">
            <Badge variant="outline" className="border-[#E5484D]/40 bg-[#E5484D]/10 text-[#B0262A]">
              <Lock className="size-3" /> Password Required
            </Badge>
          </div>
          <DialogTitle>Delete all MongoDB snapshots?</DialogTitle>
          <DialogDescription>
            {reason === "resetAi"
              ? "The ESP32 AI brain has been reset to Level 1. Enter the backend delete password to also wipe all saved history in MongoDB."
              : "This permanently deletes every daily snapshot document in MongoDB. Enter the password configured in server/.env (DELETE_PASSWORD)."}
          </DialogDescription>
        </DialogHeader>

        <form onSubmit={handleSubmit} className="mt-4 flex flex-col gap-4">
          <div className="flex flex-col gap-1.5">
            <label htmlFor="db-delete-password" className="text-xs font-bold text-[#111111]">
              Admin Delete Password
            </label>
            <div className="relative flex items-center">
              <Input
                id="db-delete-password"
                type={showPass ? "text" : "password"}
                autoFocus
                autoComplete="current-password"
                value={password}
                onChange={(e) => setPassword(e.target.value)}
                placeholder="Enter DELETE_PASSWORD"
                className="pr-10 font-mono text-xs"
              />
              <button
                type="button"
                aria-label={showPass ? "Hide password" : "Show password"}
                onClick={() => setShowPass((v) => !v)}
                className="absolute right-2.5 inline-flex cursor-pointer items-center justify-center text-[#5C5C56] hover:text-[#111111]"
              >
                {showPass ? <EyeOff className="size-4" /> : <Eye className="size-4" />}
              </button>
            </div>
          </div>

          {error && (
            <div className="flex items-start gap-2 rounded-xl border border-[#E5484D]/35 bg-[#E5484D]/10 px-3 py-2 text-xs text-[#B0262A]">
              <AlertCircle className="mt-0.5 size-4 shrink-0" />
              <span className="font-semibold">{error}</span>
            </div>
          )}

          <div className="flex items-center justify-end gap-2">
            <Button
              type="button"
              variant="outline"
              disabled={deleting}
              onClick={() => onOpenChange(false)}
              className="h-9 rounded-xl border-black/15 bg-white px-4 text-xs font-bold"
            >
              Cancel
            </Button>
            <Button
              type="submit"
              disabled={!password.trim() || deleting}
              className="h-9 rounded-xl border border-[#B0262A]/30 bg-[#E5484D] px-4 text-xs font-extrabold text-white hover:bg-[#D1363B]"
            >
              {deleting ? (
                <>
                  <Loader2 className="size-3.5 animate-spin" /> Deleting...
                </>
              ) : (
                <>
                  <Trash2 className="size-3.5" /> Delete Data
                </>
              )}
            </Button>
          </div>
        </form>
      </DialogContent>
    </Dialog>
  )
}
