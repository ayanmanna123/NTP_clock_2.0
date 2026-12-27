import { cva } from "class-variance-authority"
import { cn } from "cn"

const badgeVariants = cva(
  "inline-flex items-center justify-center gap-1.5 rounded-full border px-2.5 py-0.5 text-[11px] font-semibold tracking-tight whitespace-nowrap transition-colors [&_svg]:size-3 [&_svg]:shrink-0",
  {
    variants: {
      variant: {
        default: "border-transparent bg-primary text-primary-foreground",
        secondary: "border-border bg-secondary text-secondary-foreground",
        outline: "border-border bg-white/80 text-foreground",
        lime: "border-black/15 bg-[#C4F041] text-[#111111]",
        orange: "border-black/15 bg-[#FF7A2F] text-[#111111]",
        blue: "border-black/15 bg-[#4F8CFF] text-white",
        sage: "border-black/15 bg-[#9DB89A] text-[#111111]",
        dark: "border-white/15 bg-[#111111] text-[#F5F5F0]",
        destructive: "border-destructive/30 bg-destructive/10 text-destructive",
      },
    },
    defaultVariants: {
      variant: "default",
    },
  }
)

function Badge({ className, variant, ...props }) {
  return (
    <span
      data-slot="badge"
      className={cn(badgeVariants({ variant }), className)}
      {...props}
    />
  )
}

export { Badge }
