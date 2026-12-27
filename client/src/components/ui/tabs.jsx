import { Tabs as TabsPrimitive } from "@base-ui/react/tabs"
import { cn } from "cn"

function Tabs({ className, ...props }) {
  return (
    <TabsPrimitive.Root
      data-slot="tabs"
      className={cn("flex flex-col gap-4", className)}
      {...props}
    />
  )
}

function TabsList({ className, ...props }) {
  return (
    <TabsPrimitive.List
      data-slot="tabs-list"
      className={cn(
        "flex w-full flex-wrap items-center gap-1 rounded-2xl border border-black/12 bg-[#ECECE5] p-1 shadow-inner sm:inline-flex sm:w-fit sm:rounded-full",
        className
      )}
      {...props}
    />
  )
}

function TabsTrigger({ className, ...props }) {
  return (
    <TabsPrimitive.Tab
      data-slot="tabs-trigger"
      className={cn(
        "inline-flex flex-1 items-center justify-center gap-1.5 rounded-xl px-2.5 py-2 text-[11px] font-semibold text-[#4E4E49] whitespace-nowrap transition-all outline-none hover:text-[#111111] data-[active]:bg-[#111111] data-[active]:text-[#C4F041] data-[active]:shadow-sm focus-visible:ring-2 focus-visible:ring-[#111111]/30 sm:flex-initial sm:rounded-full sm:px-3.5 sm:py-1.5 sm:text-xs",
        className
      )}
      {...props}
    />
  )
}

function TabsContent({ className, ...props }) {
  return (
    <TabsPrimitive.Panel
      data-slot="tabs-content"
      className={cn("outline-none", className)}
      {...props}
    />
  )
}

export { Tabs, TabsList, TabsTrigger, TabsContent }
