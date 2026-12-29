import {
  ArrowUpRight,
  BellRing,
  Check,
  Clock,
  Cpu,
  Droplets,
  Gamepad2,
  Moon,
  Radio,
  ShieldCheck,
  Sparkles,
  Terminal,
  Wifi,
  Zap,
} from "lucide-react"
import { Badge } from "@/components/ui/badge"
import { Button } from "@/components/ui/button"
import { Card, CardContent, CardHeader, CardTitle } from "@/components/ui/card"
import {
  Accordion,
  AccordionContent,
  AccordionItem,
  AccordionTrigger,
} from "@/components/ui/accordion"
import { Reveal } from "@/hooks/useScrollReveal"

export function BrandMark({ size = "md" }) {
  const s =
    size === "lg"
      ? "size-14 rounded-2xl shadow-lg"
      : size === "sm"
      ? "size-7 rounded-xl shadow-sm"
      : "size-8 rounded-xl shadow-sm"
  const icon = size === "lg" ? "size-7" : size === "sm" ? "size-3.5" : "size-4"
  const dot =
    size === "lg"
      ? "-right-1.5 -top-1.5 size-4 border-[3px]"
      : "-right-1 -top-1 size-2.5 border-2"
  return (
    <span className={`relative inline-flex ${s} items-center justify-center bg-[#111111] text-[#C4F041]`}>
      <Clock className={icon} strokeWidth={2.5} />
      <span className={`absolute ${dot} rounded-full border-[#F5F5F0] bg-[#C4F041]`} />
    </span>
  )
}

export function MarqueeBanner() {
  const items = [
    "ESP32-C3 SuperMini",
    "MAX7219 64×8 LED Matrix",
    "Atomic NTP Sync",
    "Zero Cloud Required",
    "Live Wi-Fi Telemetry",
    "Water Bucket Physics",
    "On-Device RL Pong AI",
    "Auto Deep Sleep",
    "Weather & AQI Ticker",
    "React + Tailwind + shadcn/ui",
  ]
  return (
    <div className="relative overflow-hidden border-y border-black/12 bg-[#111111] py-3.5 text-[#F5F5F0]">
      <div className="animate-marquee flex items-center gap-8">
        {[...items, ...items].map((label, i) => (
          <span
            key={i}
            className="inline-flex items-center gap-3 whitespace-nowrap text-xs font-bold tracking-wide uppercase"
          >
            <span
              className={`size-2.5 rounded-sm ${
                i % 4 === 0
                  ? "bg-[#C4F041] rotate-12"
                  : i % 4 === 1
                  ? "bg-[#FF7A2F] rounded-full"
                  : i % 4 === 2
                  ? "bg-[#4F8CFF] -rotate-12"
                  : "bg-[#9DB89A] rounded-full"
              }`}
            />
            {label}
          </span>
        ))}
      </div>
    </div>
  )
}

export function WhySection() {
  const cards = [
    {
      pain: "Reflashing Arduino IDE just to change text",
      solution: "Push custom scrolling tickers & toggles over Wi-Fi in one click.",
      tag: "Instant Updates",
      bg: "bg-[#C4F041]",
      rotate: "-rotate-1",
      icon: Zap,
    },
    {
      pain: "Blind to heap leaks, die temp & RSSI drops",
      solution: "Watch live CPU%, RAM watermarks, Flash ROM & Wi-Fi dBm every 2s.",
      tag: "Live Telemetry",
      bg: "bg-[#FFFFFF]",
      rotate: "rotate-1",
      icon: Cpu,
    },
    {
      pain: "Harsh LED glare lighting up the room at 3 AM",
      solution: "Smart night dimming plus scheduled RTC deep sleep & instant wake.",
      tag: "Sleep Smart",
      bg: "bg-[#9DB89A]/55",
      rotate: "-rotate-[0.8deg]",
      icon: Moon,
    },
    {
      pain: "Static boring clocks that only show digits",
      solution: "Dual water-bucket physics, stopwatch & a neural-net Pong AI inside.",
      tag: "Playful Firmware",
      bg: "bg-[#FFF1A8]",
      rotate: "rotate-[0.9deg]",
      icon: Gamepad2,
    },
  ]

  return (
    <section id="why" className="mx-auto max-w-6xl px-4 py-20 sm:px-6 lg:py-24">
      <Reveal className="mx-auto max-w-2xl text-center">
        <p className="font-hand text-2xl sm:text-3xl font-semibold text-[#FF7A2F]">
          why ditch clunky serial monitors?
        </p>
        <h2 className="mt-2 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.02] text-[#111111]">
          Everything your desk clock{" "}
          <span className="font-serif-italic font-normal text-[#111111]/85">actually</span>{" "}
          needed.
        </h2>
        <p className="mt-4 text-sm sm:text-base text-[#5C5C56] leading-relaxed">
          Your ESP32 firmware already packs an HTTP server, SNTP engine, weather fetcher, and
          physics simulator. ChronoLoop wraps it in a fast, tactile Wi-Fi cockpit.
        </p>
      </Reveal>

      <div className="mt-12 grid gap-5 sm:grid-cols-2 lg:grid-cols-4">
        {cards.map((item, idx) => {
          const Icon = item.icon
          return (
            <Reveal key={item.tag} delay={idx * 70}>
              <div
                className={`group flex h-full flex-col justify-between rounded-3xl border border-black/14 ${item.bg} p-5 loop-shadow transition-all duration-300 hover:-translate-y-1.5 hover:rotate-0 ${item.rotate}`}
              >
                <div>
                  <div className="flex items-center justify-between">
                    <span className="flex size-10 items-center justify-center rounded-2xl border border-black/12 bg-[#111111] text-[#C4F041]">
                      <Icon className="size-4.5" />
                    </span>
                    <Badge variant="outline" className="bg-white/75 text-[10px]">
                      {item.tag}
                    </Badge>
                  </div>
                  <p className="mt-4 text-xs font-semibold text-[#111111]/55 line-through decoration-[#FF7A2F] decoration-2">
                    {item.pain}
                  </p>
                  <p className="mt-2 text-base font-extrabold tracking-tight text-[#111111] leading-snug">
                    {item.solution}
                  </p>
                </div>
                <div className="mt-5 flex items-center gap-1.5 text-[11px] font-bold text-[#111111]/80">
                  <Check className="size-3.5" /> Built into ESP32 firmware
                </div>
              </div>
            </Reveal>
          )
        })}
      </div>
    </section>
  )
}

export function FeatureTourSection({ onJumpToStudio }) {
  const features = [
    {
      eyebrow: "01 • precision timekeeping",
      title: "Dual-source NTP sync with zero drift.",
      desc: "Natively queries pool.ntp.org and time.google.com on your ESP32-C3 with an automatic HTTP Date fallback if UDP port 123 is blocked on your router.",
      frameBg: "bg-[#C4F041]",
      badge: "NTP + HTTP",
      notifTitle: "Time synced automatically",
      notifSub: "IST UTC+5.5 • pool.ntp.org",
      icon: Clock,
      points: [
        "12-hour & 24-hour clock rotation",
        "Auto date ticker + built-in holiday list",
        "Persistent EEPROM preferences across reboots",
      ],
    },
    {
      eyebrow: "02 • ambient desk info",
      title: "Weather, AQI & water physics on 512 LEDs.",
      desc: "Scroll live temperature, min/max, wind speed, and air quality between animated 24-hour and 60-minute droplet buckets that actually collide and drain.",
      frameBg: "bg-[#4F8CFF]",
      badge: "Weather + Buckets",
      notifTitle: "Left bucket drop triggered",
      notifSub: "24h column • 60m column synced",
      icon: Droplets,
      points: [
        "Live temperature, weather & AQI feed",
        "Test Drop, Collide & Drain animations remotely",
        "Custom scrolling message banner up to 60 chars",
      ],
    },
    {
      eyebrow: "03 • on-device intelligence",
      title: "Train a neural-net Pong AI on a microcontroller.",
      desc: "Watch a real reinforcement-learning agent play Pong right on the 64×8 matrix. Trigger headless training episodes, tune gravity, and reset the brain over Wi-Fi.",
      frameBg: "bg-[#FF7A2F]",
      badge: "Pure RL NN",
      notifTitle: "Training batch complete",
      notifSub: "Runs headless RL batches on ESP32-C3",
      icon: Sparkles,
      points: [
        "Live score, best high score & level progression",
        "Adjust gravity & base ball speed in real time",
        "Auto-disables buckets so gameplay runs smoothly",
      ],
    },
  ]

  return (
    <section id="features" className="mx-auto max-w-6xl px-4 py-16 sm:px-6 lg:py-24">
      <Reveal className="mb-12 flex flex-col gap-3 md:flex-row md:items-end md:justify-between">
        <div>
          <p className="font-hand text-2xl sm:text-3xl font-semibold text-[#4F8CFF]">
            guided product tour
          </p>
          <h2 className="mt-1 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.02]">
            Crafted for makers,{" "}
            <span className="font-serif-italic font-normal">built for daily use.</span>
          </h2>
        </div>
        <Button
          variant="outline"
          onClick={onJumpToStudio}
          className="h-10 w-fit rounded-full border-black/15 bg-white px-5 text-xs font-bold hover:bg-[#C4F041]"
        >
          Open Live Studio <ArrowUpRight className="size-3.5" />
        </Button>
      </Reveal>

      <div className="flex flex-col gap-8">
        {features.map((f, idx) => {
          const Icon = f.icon
          const reversed = idx % 2 === 1
          return (
            <Reveal key={f.title}>
              <div
                className={`grid items-center gap-6 rounded-[2rem] border border-black/14 bg-white p-5 sm:p-8 loop-shadow lg:grid-cols-12 ${
                  reversed ? "lg:flex-row-reverse" : ""
                }`}
              >
                <div className={`lg:col-span-6 ${reversed ? "lg:order-2" : ""}`}>
                  <p className="font-hand text-xl font-bold text-[#5C5C56]">{f.eyebrow}</p>
                  <h3 className="mt-2 text-2xl sm:text-3xl font-extrabold tracking-tight text-[#111111] leading-tight">
                    {f.title}
                  </h3>
                  <p className="mt-3 text-sm text-[#5C5C56] leading-relaxed">{f.desc}</p>
                  <ul className="mt-5 flex flex-col gap-2.5">
                    {f.points.map((pt) => (
                      <li key={pt} className="flex items-center gap-2.5 text-xs font-semibold text-[#111111]">
                        <span className="flex size-5 shrink-0 items-center justify-center rounded-full bg-[#C4F041] border border-black/12">
                          <Check className="size-3" strokeWidth={3} />
                        </span>
                        {pt}
                      </li>
                    ))}
                  </ul>
                </div>

                {/* Bold Loopsii-style color-blocked visual frame */}
                <div className={`lg:col-span-6 ${reversed ? "lg:order-1" : ""}`}>
                  <div
                    className={`relative overflow-hidden rounded-3xl border border-black/15 ${f.frameBg} p-6 sm:p-8`}
                  >
                    <div className="absolute -right-8 -top-8 size-32 rounded-full border-2 border-black/10 bg-white/20" />
                    <div className="absolute -bottom-6 -left-6 size-24 rotate-12 rounded-2xl border-2 border-black/10 bg-black/10" />

                    {/* Simulated floating notification card */}
                    <div className="relative z-10 flex flex-col gap-3">
                      <div className="flex items-center justify-between">
                        <Badge variant="dark" className="font-mono text-[10px]">
                          {f.badge}
                        </Badge>
                        <span className="flex size-8 items-center justify-center rounded-full bg-white/90 text-[#111111] border border-black/12">
                          <Icon className="size-4" />
                        </span>
                      </div>

                      <div className="rounded-2xl border border-black/15 bg-[#111111] p-4 text-[#F5F5F0] shadow-xl">
                        <div className="flex items-start gap-3">
                          <span className="mt-0.5 flex size-8 shrink-0 items-center justify-center rounded-xl bg-[#C4F041] text-[#111111]">
                            <BellRing className="size-4" />
                          </span>
                          <div>
                            <p className="text-xs font-bold">{f.notifTitle}</p>
                            <p className="mt-0.5 font-mono text-[11px] text-white/65">
                              {f.notifSub}
                            </p>
                          </div>
                        </div>
                      </div>

                      <div className="ml-auto w-full rounded-2xl border border-black/12 bg-white/95 px-4 py-3 shadow-md sm:w-[86%]">
                        <div className="flex items-center justify-between text-[11px]">
                          <span className="font-bold text-[#111111]">Wi-Fi Endpoint Ready</span>
                          <span className="inline-flex items-center gap-1 font-mono text-[10px] font-bold text-[#111111]">
                            <Wifi className="size-3 text-[#4F8CFF]" /> 200 OK
                          </span>
                        </div>
                      </div>
                    </div>
                  </div>
                </div>
              </div>
            </Reveal>
          )
        })}
      </div>
    </section>
  )
}

export function ArchitectureSection() {
  const pins = [
    { esp: "GPIO 6", max: "DIN (Data In)", color: "bg-[#C4F041]" },
    { esp: "GPIO 7", max: "CS / LOAD", color: "bg-[#4F8CFF] text-white" },
    { esp: "GPIO 4", max: "CLK (Clock)", color: "bg-[#FF7A2F]" },
    { esp: "5V / GND", max: "Power Rail (8 modules)", color: "bg-[#9DB89A]" },
  ]

  const endpoints = [
    { path: "/sys/status", method: "GET", desc: "CPU%, die temp, RAM heap, Flash, Wi-Fi RSSI & net bytes" },
    { path: "/telemetry/status", method: "GET", desc: "MongoDB PUT status, win-rate trigger, cooldown & heap" },
    { path: "/settings", method: "GET", desc: "Live EEPROM display toggles, brightness, custom text & sleep" },
    { path: "/events", method: "GET", desc: "Read synced holidays (/holidays.csv) & friends' birthdays" },
    { path: "/holidays", method: "POST", desc: "Overwrite public holidays CSV without touching birthdays" },
    { path: "/birthdays", method: "POST", desc: "Save permanent friends' birthdays CSV to SPIFFS" },
    { path: "/update", method: "GET", desc: "Save display toggles, custom text, brightness & deep sleep" },
    { path: "/stopwatch", method: "GET", desc: "Start, stop, reset or show stopwatch on matrix" },
    { path: "/buckets", method: "GET", desc: "Toggle water buckets & trigger drop / collide / drain" },
    { path: "/game", method: "GET", desc: "Launch AI Pong, train headless episodes, reset brain" },
    { path: "/game/config", method: "GET", desc: "Live physics tuning: gravity, base speed & paddle speed" },
    { path: "/sleep", method: "GET", desc: "Enter RTC deep sleep for N hours or until morning" },
  ]

  return (
    <section id="architecture" className="mx-auto max-w-6xl px-4 py-16 sm:px-6 lg:py-24">
      <Reveal className="mb-10 max-w-2xl">
        <p className="font-hand text-2xl sm:text-3xl font-semibold text-[#111111]">
          hardware &amp; api blueprint
        </p>
        <h2 className="mt-1 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.02]">
          Wired straight to your{" "}
          <span className="inline-block rounded-2xl bg-[#C4F041] px-2.5 py-0.5 text-[#111111]">
            ESP32-C3.
          </span>
        </h2>
      </Reveal>

      <div className="grid gap-6 lg:grid-cols-12">
        <Reveal className="lg:col-span-5">
          <Card className="h-full bg-[#111111] text-[#F5F5F0] border-white/10">
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2 text-[#F5F5F0]">
                  <Terminal className="size-4 text-[#C4F041]" /> MAX7219 Pinout
                </CardTitle>
                <Badge variant="lime" className="font-mono text-[10px]">
                  ESP32-C3 SuperMini
                </Badge>
              </div>
            </CardHeader>
            <CardContent className="flex flex-col gap-3">
              {pins.map((p) => (
                <div
                  key={p.esp}
                  className="flex items-center justify-between rounded-2xl border border-white/10 bg-white/5 px-4 py-3"
                >
                  <span className={`rounded-lg px-2.5 py-1 font-mono text-xs font-bold text-[#111111] ${p.color}`}>
                    {p.esp}
                  </span>
                  <span className="hidden font-mono text-xs text-white/50 sm:inline">──────▶</span>
                  <span className="text-right text-xs font-bold text-white">{p.max}</span>
                </div>
              ))}
              <div className="mt-2 rounded-2xl border border-[#C4F041]/25 bg-[#C4F041]/10 p-3.5 text-[11px] leading-relaxed text-[#E5F7B0]">
                <span className="font-bold text-[#C4F041]">Local Wi-Fi Note:</span> Your firmware
                already sends <code className="font-mono">Access-Control-Allow-Origin: *</code> on
                JSON status endpoints so this React app reads live telemetry directly over LAN.
              </div>
            </CardContent>
          </Card>
        </Reveal>

        <Reveal delay={90} className="lg:col-span-7">
          <Card className="h-full bg-white">
            <CardHeader>
              <div className="flex items-center justify-between">
                <CardTitle className="flex items-center gap-2">
                  <Radio className="size-4 text-[#4F8CFF]" /> Live HTTP Endpoints
                </CardTitle>
                <Badge variant="outline" className="font-mono text-[10px]">
                  Port 80 • LAN
                </Badge>
              </div>
            </CardHeader>
            <CardContent className="flex flex-col gap-2">
              {endpoints.map((ep) => (
                <div
                  key={ep.path}
                  className="flex flex-col gap-1 rounded-xl border border-black/8 bg-[#F8F8F4] px-3.5 py-2.5 sm:flex-row sm:items-center sm:justify-between"
                >
                  <div className="flex items-center gap-2">
                    <span className="rounded-md bg-[#111111] px-1.5 py-0.5 font-mono text-[10px] font-bold text-[#C4F041]">
                      {ep.method}
                    </span>
                    <code className="break-all font-mono text-xs font-bold text-[#111111] sm:break-normal">{ep.path}</code>
                  </div>
                  <p className="text-[11px] text-[#5C5C56] sm:text-right">{ep.desc}</p>
                </div>
              ))}
            </CardContent>
          </Card>
        </Reveal>
      </div>
    </section>
  )
}

export function FaqSection() {
  const faqs = [
    {
      q: "How do I find my ESP32 clock's Wi-Fi IP address?",
      a: "When the ESP32-C3 boots and connects to your Wi-Fi network, it displays its static IP address directly across the 64×8 MAX7219 LED matrix (and prints it on the 115200 baud Serial Monitor). Click 'Connect ESP32' and type that IP.",
    },
    {
      q: "What shows before I connect my ESP32?",
      a: "All live telemetry cards display '--' until you connect your ESP32 over Wi-Fi. No fake or hardcoded sensor/AI data is shown—as soon as you pair your IP, every panel streams directly from your device.",
    },
    {
      q: "Why doesn't the browser connect from an HTTPS domain?",
      a: "Modern browsers block HTTPS pages from making plain HTTP requests to local LAN devices (mixed content). Run this Vite app locally over http://localhost:5173 (or serve it on your LAN) so direct Wi-Fi control works cleanly.",
    },
    {
      q: "Does my clock need the internet or any cloud account?",
      a: "Zero cloud account required. This dashboard talks directly to your ESP32 over your local Wi-Fi network. The ESP32 only accesses public NTP servers and weather APIs directly.",
    },
    {
      q: "What happens when I trigger Deep Sleep?",
      a: "The ESP32 turns off the MAX7219 display, holds GPIO pins cleanly, and enters RTC timer sleep until the configured wake hour (default 7 AM) or until your chosen sleep duration expires.",
    },
  ]

  return (
    <section id="faq" className="mx-auto max-w-3xl px-4 py-16 sm:px-6 lg:py-24">
      <Reveal className="mb-10 text-center">
        <p className="font-hand text-2xl sm:text-3xl font-semibold text-[#FF7A2F]">
          got questions?
        </p>
        <h2 className="mt-1 text-3xl sm:text-4xl font-extrabold tracking-[-0.035em]">
          Frequently asked.
        </h2>
      </Reveal>

      <Reveal>
        <Accordion defaultValue={["item-0"]}>
          {faqs.map((item, idx) => (
            <AccordionItem key={item.q} value={`item-${idx}`}>
              <AccordionTrigger>{item.q}</AccordionTrigger>
              <AccordionContent>{item.a}</AccordionContent>
            </AccordionItem>
          ))}
        </Accordion>
      </Reveal>
    </section>
  )
}

export function ClosingCta({ onOpenConnect, onJumpToStudio }) {
  return (
    <section className="mx-auto max-w-6xl px-4 pb-16 pt-6 sm:px-6">
      <Reveal>
        <div className="grid-paper-dark relative overflow-hidden rounded-[2.5rem] border border-black/20 px-6 py-16 text-center text-[#F5F5F0] sm:px-12 sm:py-20 loop-shadow-lg">
          {/* Playful orbiting shapes */}
          <span
            style={{ "--rot": "14deg" }}
            className="animate-float-slow pointer-events-none absolute left-8 top-8 hidden size-14 rounded-2xl bg-[#C4F041] sm:block"
          />
          <span
            style={{ "--rot": "-10deg" }}
            className="animate-float-alt pointer-events-none absolute right-10 top-12 hidden size-12 rounded-full bg-[#FF7A2F] sm:block"
          />
          <span
            style={{ "--rot": "20deg" }}
            className="animate-float-alt pointer-events-none absolute bottom-10 left-16 hidden h-8 w-20 rounded-full bg-[#4F8CFF] sm:block"
          />
          <span
            style={{ "--rot": "-16deg" }}
            className="animate-float-slow pointer-events-none absolute bottom-8 right-14 hidden size-10 rotate-45 rounded-xl bg-[#9DB89A] sm:block"
          />

          <div className="relative z-10 mx-auto max-w-2xl">
            <p className="font-hand text-3xl text-[#C4F041]">ready when you are</p>
            <h2 className="mt-2 text-3xl sm:text-5xl font-extrabold tracking-[-0.035em] leading-[1.03]">
              Give your MAX7219 matrix a real cockpit.
            </h2>
            <p className="mx-auto mt-4 max-w-lg text-sm sm:text-base text-white/70">
              Pair with your ESP32-C3 over local Wi-Fi in seconds. Manage clocks, weather,
              physics droplets, AI Pong, and system telemetry from one clean interface.
            </p>
            <div className="mt-8 flex flex-wrap items-center justify-center gap-3">
              <Button
                onClick={onOpenConnect}
                className="h-12 rounded-full bg-[#C4F041] px-7 text-sm font-extrabold text-[#111111] hover:bg-[#B4E22E]"
              >
                <Wifi className="size-4" /> Connect Your ESP32
              </Button>
              <Button
                variant="outline"
                onClick={onJumpToStudio}
                className="h-12 rounded-full border-white/25 bg-white/10 px-7 text-sm font-bold text-white hover:bg-white/20 hover:text-white"
              >
                Open Live Studio
              </Button>
            </div>
          </div>
        </div>
      </Reveal>
    </section>
  )
}

export function Footer() {
  return (
    <footer className="border-t border-black/10 bg-[#F5F5F0]/80">
      <div className="mx-auto flex max-w-6xl flex-col items-center justify-between gap-4 px-4 py-8 sm:flex-row sm:px-6">
        <div className="flex items-center gap-2.5">
          <BrandMark size="sm" />
          <div>
            <p className="text-sm font-extrabold tracking-tight text-[#111111]">ChronoLoop</p>
            <p className="text-[11px] text-[#5C5C56]">ESP32-C3 NTP Matrix Clock 2.0</p>
          </div>
        </div>

        <div className="flex flex-wrap items-center justify-center gap-5 text-xs font-semibold text-[#5C5C56]">
          <a href="#studio" className="transition-colors hover:text-[#111111]">Live Studio</a>
          <a href="#analytics" className="transition-colors hover:text-[#111111]">Timeline</a>
          <a href="#why" className="transition-colors hover:text-[#111111]">Why</a>
          <a href="#features" className="transition-colors hover:text-[#111111]">Features</a>
          <a href="#architecture" className="transition-colors hover:text-[#111111]">Pinout &amp; API</a>
          <a href="#faq" className="transition-colors hover:text-[#111111]">FAQ</a>
        </div>

        <div className="flex items-center gap-2">
          <Badge variant="outline" className="gap-1 font-mono text-[10px]">
            <ShieldCheck className="size-3" /> Local LAN Only
          </Badge>
          <span className="text-[11px] text-[#5C5C56]">© 2026</span>
        </div>
      </div>
    </footer>
  )
}
