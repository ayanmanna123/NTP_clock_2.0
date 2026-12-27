import { useEffect, useState } from "react"
import { RotateCw } from "lucide-react"

// Clean geometric SVG path primitives (100x100 viewBox)
const PATHS = {
  square: "M0,0 H100 V100 H0 Z",
  circle:
    "M50,0 C77.61,0 100,22.39 100,50 C100,77.61 77.61,100 50,100 C22.39,100 0,77.61 0,50 C0,22.39 22.39,0 50,0 Z",
  diamond: "M50,0 L100,50 L50,100 L0,50 Z",
  arch: "M0,100 V50 C0,22.39 22.39,0 50,0 C77.61,0 100,22.39 100,50 V100 Z",
  quarterBr: "M0,0 H100 V44.7 C100,75.25 75.25,100 44.7,100 H0 Z",
  quarterTl: "M0,0 H100 V50 C72.39,50 50,72.39 50,100 H0 Z",
  scoopTl: "M50,0 H100 V100 H0 V50 C27.61,50 50,27.61 50,0 Z",
  scoopTr: "M0,0 H50 C50,27.61 72.39,50 100,50 V100 H0 Z",
  scoopBl: "M0,0 H100 V100 H50 C50,72.39 27.61,50 0,50 Z",
  leaf: "M100,0 C44.77,0 0,44.77 0,100 C55.23,100 100,55.23 100,0 Z",
  triTl: "M0,0 H100 L0,100 Z",
  triTr: "M0,0 H100 V100 Z",
  triBr: "M100,0 V100 H0 Z",
  triBl: "M0,0 V100 H100 Z",
}

const PALETTE = {
  lime: "#C4F041",
  limeSoft: "#E5FA6A",
  sky: "#BDE5FB",
  sage: "#AEC0AC",
  coral: "#F08A68",
  apricot: "#F4C284",
  steel: "#9FB0C2",
}

// 21-column x 3-row architectural mosaic (center cell 2/11 holds the rotating emblem)
const TILES = [
  // Row 1
  { col: 2, row: 1, shape: "quarterTl", color: "sky", drift: -8, delay: 0.1 },
  { col: 3, row: 1, shape: "quarterBr", color: "steel", drift: 5, delay: 0.25 },
  { col: 4, row: 1, shape: "triTr", color: "sage", drift: -4, delay: 0.35 },
  { col: 5, row: 1, shape: "scoopTr", color: "apricot", drift: 6, delay: 0.15 },
  { col: 6, row: 1, shape: "square", color: "sky", drift: 14, delay: 0.05 },
  { col: 7, row: 1, shape: "square", color: "sage", drift: -6, delay: 0.3 },
  { col: 8, row: 1, shape: "scoopTl", color: "coral", drift: 12, delay: 0.18 },
  { col: 10, row: 1, shape: "square", color: "lime", drift: -7, delay: 0.12 },
  { col: 11, row: 1, shape: "diamond", color: "sage", drift: 6, delay: 0.22 },
  { col: 12, row: 1, shape: "square", color: "lime", drift: -10, delay: 0.08 },
  { col: 13, row: 1, shape: "square", color: "coral", drift: 8, delay: 0.28 },
  { col: 14, row: 1, shape: "scoopTl", color: "apricot", drift: -6, delay: 0.16 },
  { col: 17, row: 1, shape: "square", color: "limeSoft", drift: 10, delay: 0.26 },
  { col: 19, row: 1, shape: "quarterBr", color: "lime", drift: -12, delay: 0.14 },
  { col: 20, row: 1, shape: "diamond", color: "sky", drift: 6, delay: 0.32 },
  { col: 21, row: 1, shape: "square", color: "sky", drift: 10, delay: 0.2 },

  // Row 2
  { col: 2, row: 2, shape: "square", color: "sky", drift: 6, delay: 0.24 },
  { col: 4, row: 2, shape: "triBl", color: "limeSoft", drift: -8, delay: 0.19 },
  { col: 5, row: 2, shape: "quarterTl", color: "sky", drift: 5, delay: 0.27 },
  { col: 7, row: 2, shape: "square", color: "lime", drift: -5, delay: 0.11 },
  { col: 8, row: 2, shape: "circle", color: "apricot", drift: 12, delay: 0.09 },
  { col: 9, row: 2, shape: "square", color: "coral", drift: -10, delay: 0.21 },
  { col: 10, row: 2, shape: "triTl", color: "sky", drift: 6, delay: 0.13 },
  // 2 / 11 reserved for central coral rotating emblem
  { col: 12, row: 2, shape: "scoopBl", color: "sky", drift: -8, delay: 0.07 },
  { col: 13, row: 2, shape: "square", color: "sage", drift: 9, delay: 0.17 },
  { col: 14, row: 2, shape: "square", color: "sage", drift: -5, delay: 0.29 },
  { col: 15, row: 2, shape: "triBr", color: "lime", drift: -11, delay: 0.15 },
  { col: 17, row: 2, shape: "triBr", color: "steel", drift: 8, delay: 0.23 },
  { col: 18, row: 2, shape: "square", color: "lime", drift: -7, delay: 0.06 },
  { col: 19, row: 2, shape: "triTr", color: "lime", drift: 10, delay: 0.31 },
  { col: 20, row: 2, shape: "triTl", color: "apricot", drift: -6, delay: 0.18 },
  { col: 21, row: 2, shape: "leaf", color: "lime", drift: 11, delay: 0.25 },

  // Row 3
  { col: 3, row: 3, shape: "square", color: "sky", drift: -9, delay: 0.22 },
  { col: 4, row: 3, shape: "triTl", color: "steel", drift: 6, delay: 0.14 },
  { col: 5, row: 3, shape: "square", color: "steel", drift: -5, delay: 0.3 },
  { col: 6, row: 3, shape: "arch", color: "sage", drift: 7, delay: 0.08 },
  { col: 7, row: 3, shape: "triBl", color: "limeSoft", drift: -10, delay: 0.16 },
  { col: 9, row: 3, shape: "quarterTl", color: "sage", drift: 11, delay: 0.26 },
  { col: 10, row: 3, shape: "arch", color: "coral", drift: -7, delay: 0.12 },
  { col: 11, row: 3, shape: "scoopBl", color: "sage", drift: 9, delay: 0.2 },
  { col: 12, row: 3, shape: "circle", color: "limeSoft", drift: -6, delay: 0.1 },
  { col: 13, row: 3, shape: "arch", color: "sky", drift: 8, delay: 0.28 },
  { col: 14, row: 3, shape: "diamond", color: "lime", drift: -8, delay: 0.19 },
  { col: 16, row: 3, shape: "triBl", color: "limeSoft", drift: 7, delay: 0.05 },
  { col: 17, row: 3, shape: "leaf", color: "sky", drift: -9, delay: 0.24 },
  { col: 18, row: 3, shape: "square", color: "apricot", drift: 6, delay: 0.13 },
  { col: 20, row: 3, shape: "square", color: "coral", drift: -7, delay: 0.21 },
]

// Compact mobile mosaic (9 cols x 3 rows) so shapes stay crisp on narrow screens
const MOBILE_TILES = [
  { col: 1, row: 1, shape: "triTr", color: "apricot" },
  { col: 2, row: 1, shape: "square", color: "lime" },
  { col: 3, row: 1, shape: "sageSquare", color: "sage" },
  { col: 4, row: 1, shape: "scoopTl", color: "coral" },
  { col: 6, row: 1, shape: "triBr", color: "sage" },
  { col: 7, row: 1, shape: "quarterBr", color: "lime" },
  { col: 9, row: 1, shape: "triBl", color: "limeSoft" },

  { col: 1, row: 2, shape: "arch", color: "sky" },
  { col: 2, row: 2, shape: "circle", color: "limeSoft" },
  { col: 3, row: 2, shape: "scoopTl", color: "coral" },
  { col: 4, row: 2, shape: "triBl", color: "sage" },
  // 2 / 5 central coral mark
  { col: 6, row: 2, shape: "leaf", color: "sky" },
  { col: 7, row: 2, shape: "arch", color: "sky" },
  { col: 8, row: 2, shape: "triBr", color: "coral" },
  { col: 9, row: 2, shape: "scoopTl", color: "apricot" },

  { col: 1, row: 3, shape: "triBl", color: "sage" },
  { col: 3, row: 3, shape: "square", color: "apricot" },
  { col: 4, row: 3, shape: "square", color: "coral" },
  { col: 5, row: 3, shape: "square", color: "sage" },
  { col: 6, row: 3, shape: "square", color: "limeSoft" },
  { col: 8, row: 3, shape: "scoopBl", color: "lime" },
  { col: 9, row: 3, shape: "square", color: "sage" },
]

export function HeroMosaic({ statusLabel, isConnected }) {
  const [revealed, setRevealed] = useState(false)

  useEffect(() => {
    const id = requestAnimationFrame(() => setRevealed(true))
    return () => cancelAnimationFrame(id)
  }, [])

  return (
    <div
      className="relative mx-auto mt-6 w-full px-2 pb-2 sm:mt-8 sm:px-10"
      style={{ maxWidth: "min(1260px, 165vh)" }}
    >
      <div className="relative">
        {/* Extending architectural hairline blueprint borders */}
        <div className="pointer-events-none absolute inset-0">
          <div className="absolute -left-[100vw] -right-[100vw] -top-px h-px bg-black/14" />
          <div className="absolute -bottom-px -left-[100vw] -right-[100vw] h-px bg-black/14" />
          <div className="absolute inset-y-0 -left-px w-px bg-black/14" />
          <div className="absolute inset-y-0 -right-px w-px bg-black/14" />
        </div>

        {/* 4 Corner Handles + Labels */}
        <div className="pointer-events-none absolute inset-0 z-10">
          <div className="absolute -left-px -top-px -translate-x-1/2 -translate-y-1/2">
            <div className="size-2.5 bg-[#111111]" />
            <span className="absolute bottom-4 left-3 whitespace-nowrap font-mono text-[10px] font-bold tracking-widest text-[#111111] uppercase sm:bottom-5 sm:left-auto sm:right-4">
              NTP Sync
            </span>
          </div>
          <div className="absolute -right-px -top-px translate-x-1/2 -translate-y-1/2">
            <div className="size-2.5 bg-[#111111]" />
            <span className="absolute bottom-4 right-3 whitespace-nowrap font-mono text-[10px] font-bold tracking-widest text-[#111111] uppercase sm:bottom-5 sm:left-4 sm:right-auto">
              Live Matrix
            </span>
          </div>
          <div className="absolute -bottom-px -right-px translate-x-1/2 translate-y-1/2">
            <div className="size-2.5 bg-[#111111]" />
            <span className="absolute right-3 top-4 whitespace-nowrap font-mono text-[10px] font-bold tracking-widest text-[#111111] uppercase sm:left-4 sm:right-auto sm:top-5">
              {isConnected && statusLabel ? statusLabel : "Tri-Agent RL"}
            </span>
          </div>
          <div className="absolute -bottom-px -left-px -translate-x-1/2 translate-y-1/2">
            <div className="size-2.5 bg-[#111111]" />
            <span className="absolute left-3 top-4 whitespace-nowrap font-mono text-[10px] font-bold tracking-widest text-[#111111] uppercase sm:left-auto sm:right-4 sm:top-5">
              Wi-Fi Control
            </span>
          </div>
        </div>

        {/* Center-out clip-path reveal container */}
        <div
          className="relative overflow-hidden transition-[clip-path] duration-1000 ease-[cubic-bezier(0.22,1,0.36,1)]"
          style={{
            clipPath: revealed ? "inset(0px 0% 0px 0%)" : "inset(0px 44% 0px 44%)",
          }}
        >
          {/* Desktop 21x3 grid */}
          <div
            className="hidden sm:grid w-full"
            style={{
              gridTemplateColumns: "repeat(21, minmax(0, 1fr))",
              gridTemplateRows: "repeat(3, minmax(0, 1fr))",
              aspectRatio: "21 / 3",
            }}
          >
            {TILES.map((t, i) => (
              <div
                key={i}
                className="hero-mosaic-cell group relative h-full w-full transition-transform duration-300 hover:z-10 hover:scale-105"
                style={{
                  gridArea: `${t.row} / ${t.col}`,
                  "--drift": `${t.drift}px`,
                  "--delay": `${t.delay}s`,
                }}
              >
                <svg
                  className="block h-full w-full"
                  viewBox="0 0 100 100"
                  preserveAspectRatio="none"
                  aria-hidden="true"
                >
                  <path
                    d={PATHS[t.shape] || PATHS.square}
                    fill={PALETTE[t.color]}
                  />
                </svg>
              </div>
            ))}

            {/* Central Coral Rotating Emblem (2 / 11) */}
            <div
              className="flex h-full w-full items-center justify-center rounded-full bg-[#F08A68]"
              style={{ gridArea: "2 / 11" }}
            >
              <RotateCw
                className="size-[42%] text-[#111111] animate-orbit"
                strokeWidth={3.2}
                aria-hidden="true"
              />
            </div>
          </div>

          {/* Mobile 9x3 grid */}
          <div
            className="grid sm:hidden w-full"
            style={{
              gridTemplateColumns: "repeat(9, minmax(0, 1fr))",
              gridTemplateRows: "repeat(3, minmax(0, 1fr))",
              aspectRatio: "9 / 3",
            }}
          >
            {MOBILE_TILES.map((t, i) => (
              <div
                key={i}
                className="h-full w-full"
                style={{ gridArea: `${t.row} / ${t.col}` }}
              >
                <svg
                  className="block h-full w-full"
                  viewBox="0 0 100 100"
                  preserveAspectRatio="none"
                  aria-hidden="true"
                >
                  <path
                    d={PATHS[t.shape === "sageSquare" ? "square" : t.shape] || PATHS.square}
                    fill={PALETTE[t.color]}
                  />
                </svg>
              </div>
            ))}
            <div
              className="flex h-full w-full items-center justify-center rounded-full bg-[#F08A68]"
              style={{ gridArea: "2 / 5" }}
            >
              <RotateCw
                className="size-[44%] text-[#111111] animate-orbit"
                strokeWidth={3.2}
                aria-hidden="true"
              />
            </div>
          </div>
        </div>
      </div>
    </div>
  )
}
