import { Accordion as AccordionPrimitive } from "@base-ui/react/accordion"
import { ChevronDown } from "lucide-react"
import { cn } from "cn"

function Accordion({ className, ...props }) {
  return (
    <AccordionPrimitive.Root
      data-slot="accordion"
      className={cn("flex flex-col gap-3", className)}
      {...props}
    />
  )
}

function AccordionItem({ className, ...props }) {
  return (
    <AccordionPrimitive.Item
      data-slot="accordion-item"
      className={cn(
        "overflow-hidden rounded-2xl border border-black/12 bg-white transition-shadow data-[open]:shadow-[0_14px_30px_-16px_rgba(17,17,17,0.16)]",
        className
      )}
      {...props}
    />
  )
}

function AccordionTrigger({ className, children, ...props }) {
  return (
    <AccordionPrimitive.Header className="flex">
      <AccordionPrimitive.Trigger
        data-slot="accordion-trigger"
        className={cn(
          "group flex flex-1 items-center justify-between gap-4 px-5 py-4 text-left text-sm font-bold text-[#111111] transition-colors hover:bg-[#F7F7F2] outline-none focus-visible:ring-2 focus-visible:ring-inset focus-visible:ring-[#111111]/30",
          className
        )}
        {...props}
      >
        <span>{children}</span>
        <span className="flex size-7 shrink-0 items-center justify-center rounded-full border border-black/12 bg-[#F5F5F0] transition-transform duration-200 group-data-[panel-open]:rotate-180 group-data-[panel-open]:bg-[#C4F041]">
          <ChevronDown className="size-4 text-[#111111]" />
        </span>
      </AccordionPrimitive.Trigger>
    </AccordionPrimitive.Header>
  )
}

function AccordionContent({ className, children, ...props }) {
  return (
    <AccordionPrimitive.Panel
      data-slot="accordion-content"
      className={cn(
        "overflow-hidden px-5 pb-4 text-sm leading-relaxed text-[#4E4E49] transition-all",
        className
      )}
      {...props}
    >
      {children}
    </AccordionPrimitive.Panel>
  )
}

export { Accordion, AccordionItem, AccordionTrigger, AccordionContent }
