import { Slider as SliderPrimitive } from "@base-ui/react/slider"
import { cn } from "cn"

function Slider({ className, ...props }) {
  return (
    <SliderPrimitive.Root
      data-slot="slider"
      className={cn("relative flex w-full touch-none select-none items-center", className)}
      {...props}
    >
      <SliderPrimitive.Control className="flex w-full cursor-pointer items-center py-2">
        <SliderPrimitive.Track className="relative h-2 w-full grow overflow-hidden rounded-full border border-black/10 bg-[#E5E5DD]">
          <SliderPrimitive.Indicator className="h-full rounded-full bg-[#111111]" />
        </SliderPrimitive.Track>
        <SliderPrimitive.Thumb className="block size-4.5 rounded-full border-2 border-[#111111] bg-[#C4F041] shadow-sm transition-transform hover:scale-110 focus-visible:outline-none focus-visible:ring-2 focus-visible:ring-[#111111]/40" />
      </SliderPrimitive.Control>
    </SliderPrimitive.Root>
  )
}

export { Slider }
