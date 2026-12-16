// Model actions and the settings dialog. Small controls over the fleet's admin routes; every write
// lands in radiance.yaml and reloads, so the values shown come straight back from /history.
import { useEffect, useState, type ReactNode } from "react"
import { LoaderCircle, Pause, Play, Power } from "lucide-react"
import { Button } from "@/components/ui/button"
import { Dialog, DialogContent, DialogDescription, DialogHeader, DialogTitle } from "@/components/ui/dialog"
import { Input } from "@/components/ui/input"
import { Switch } from "@/components/ui/switch"
import { ToggleGroup, ToggleGroupItem } from "@/components/ui/toggle-group"
import { Tooltip, TooltipContent, TooltipTrigger } from "@/components/ui/tooltip"
import type { Fleet, FleetModel } from "@/lib/api"
import { cn } from "@/lib/utils"
import { PARK_CHOICES, fTtl, modelAction, parkMode, renameModel, saveFleetSettings, saveModelSettings, ttlChoices, useAction } from "@/lib/settings"

const BUSY_STATES = new Set(["loading", "restoring", "waiting"])

/** Park, unload or load a model; asks first when requests are active. */
export function ModelPowerButton({ model, compact = false }: { model: FleetModel; compact?: boolean }) {
  const { busy, error, run } = useAction()
  const [confirm, setConfirm] = useState<"park" | "unload" | null>(null)
  if (model.virtual) return null
  const state = model.state ?? ""
  const resident = state === "resident"
  const parked = state === "parked"
  const loading = BUSY_STATES.has(state)
  const closing = state === "closing"
  const active = (model.in_flight ?? 0) + (model.waiting ?? 0) > 0
  const doPark = () => run(() => modelAction(model.id, "park"))
  const doUnload = () => run(() => modelAction(model.id, "unload"))
  const doLoad = () => run(() => modelAction(model.id, "load"))
  const click = (action: "park" | "unload") => {
    if (active) setConfirm(action)
    else if (action === "park") doPark()
    else doUnload()
  }
  const disabled = busy || loading || closing
  const spinning = busy || closing
  const drainNote = active
    ? `${model.in_flight ?? 0} active request${(model.in_flight ?? 0) === 1 ? "" : "s"} will drain first (up to the drain timeout). `
    : ""

  const dialog = (
    <Dialog open={confirm !== null} onOpenChange={(v) => { if (!v) setConfirm(null) }}>
      <DialogContent showCloseButton={false}>
        <DialogHeader>
          <DialogTitle>{confirm === "park" ? "Park" : "Unload"} {model.id}?</DialogTitle>
          <DialogDescription>
            {drainNote}
            {confirm === "park"
              ? "Its weights leave VRAM (parked to host memory or disk, or unloaded when its idle action is Unload). The next request restores or reloads it."
              : "Its weights leave VRAM and host memory; the next request loads the model again."}
          </DialogDescription>
        </DialogHeader>
        <div className="flex flex-row justify-end gap-2">
          <Button variant="outline" onClick={() => setConfirm(null)}>Cancel</Button>
          <Button variant={confirm === "unload" ? "destructive" : "default"} disabled={busy}
            onClick={() => {
              const action = confirm
              setConfirm(null)
              if (action === "park") void doPark()
              else if (action === "unload") void doUnload()
            }}>{confirm === "park" ? "Park" : "Unload"}</Button>
        </div>
      </DialogContent>
    </Dialog>
  )

  const parkIcon = spinning ? <LoaderCircle className="animate-spin" /> : <Pause />
  const unloadIcon = spinning ? <LoaderCircle className="animate-spin" /> : <Power />
  const loadIcon = spinning ? <LoaderCircle className="animate-spin" /> : <Play />
  const showPark = resident
  const showUnload = resident || parked
  const showLoad = !resident && !loading && !closing

  if (compact) {
    const iconButton = (label: string, icon: ReactNode, fn: () => void, disabled: boolean) => (
      <Tooltip>
        <TooltipTrigger render={
          <Button variant="ghost" size="icon-xs" disabled={disabled} aria-label={error ?? label}
            onClick={(e) => { e.stopPropagation(); fn() }}>
            {icon}
          </Button>
        } />
        <TooltipContent>{error ?? label}</TooltipContent>
      </Tooltip>
    )
    if (loading || closing) {
      return <LoaderCircle className="size-3.5 animate-spin text-muted-foreground" />
    }
    return (
      <>
        <div className="flex items-center justify-end gap-0.5">
          {showLoad && iconButton("Load model", loadIcon, () => void doLoad(), disabled)}
          {showPark && iconButton("Park model", parkIcon, () => click("park"), disabled)}
          {showUnload && iconButton("Unload model", unloadIcon, () => click("unload"), disabled)}
        </div>
        {dialog}
      </>
    )
  }

  return (
    <>
      <div className="flex items-center gap-2">
        {loading || closing ? (
          <Button variant="outline" size="sm" disabled>
            {spinning ? <LoaderCircle className="animate-spin" /> : <Play />}
            {closing ? "Stopping…" : "Loading…"}
          </Button>
        ) : (
          <>
            {showLoad && (
              <Button variant="outline" size="sm" disabled={disabled} onClick={() => void doLoad()}>
                {loadIcon}Load model
              </Button>
            )}
            {showPark && (
              <Button variant="outline" size="sm" disabled={disabled} onClick={() => click("park")}>
                {parkIcon}Park
              </Button>
            )}
            {showUnload && (
              <Button variant="outline" size="sm" disabled={disabled} onClick={() => click("unload")}>
                {unloadIcon}Unload
              </Button>
            )}
          </>
        )}
        {error && <span className="max-w-64 truncate text-xs text-bad" title={error}>{error}</span>}
      </div>
      {dialog}
    </>
  )
}

function Row({ label, hint, children }: { label: string; hint?: string; children: ReactNode }) {
  return (
    <div className="flex flex-wrap items-center justify-between gap-x-4 gap-y-1.5 py-3 first:pt-0 last:pb-0">
      <div className="min-w-40 flex-1">
        <div className="text-sm font-medium">{label}</div>
        {hint && <div className="text-xs text-muted-foreground">{hint}</div>}
      </div>
      <div className="shrink-0">{children}</div>
    </div>
  )
}

function SaveError({ error }: { error: string | null }) {
  return error ? <div className="mt-3 rounded-lg border border-bad/40 bg-bad/10 px-3 py-2 text-xs break-words text-bad">{error}</div> : null
}

function NumberSetting({ label, value, unit, onSave }: { label: string; value: number; unit: string; onSave: (n: number) => Promise<boolean> }) {
  const [text, setText] = useState(String(value))
  useEffect(() => { setText(String(value)) }, [value])
  const [localError, setLocalError] = useState<string | null>(null)
  const commit = () => {
    const n = Number(text)
    if (!Number.isInteger(n) || n < 0) { setLocalError("Enter a whole number of " + unit); return }
    setLocalError(null)
    if (n !== value) void onSave(n)
  }
  return (
    <div className="flex items-center gap-2">
      <Input value={text} onChange={(e) => setText(e.target.value)} onBlur={commit}
        onKeyDown={(e) => { if (e.key === "Enter") (e.target as HTMLInputElement).blur() }}
        inputMode="numeric" className="num h-8 w-24 text-right" aria-label={label} />
      <span className="w-4 text-xs text-muted-foreground">{unit}</span>
      {localError && <span className="text-xs text-bad">{localError}</span>}
    </div>
  )
}

function ModelSettings({ model, onRenamed }: { model: FleetModel; onRenamed: (oldName: string, newName: string) => void }) {
  const { busy, error, setError, run } = useAction()
  const [priority, setPriority] = useState(String(model.priority ?? 0))
  const [name, setName] = useState(model.id)
  useEffect(() => { setPriority(String(model.priority ?? 0)) }, [model.priority])
  useEffect(() => { setName(model.id) }, [model.id])
  const saveName = async () => {
    const next = name.trim()
    if (!next || next === model.id) return
    const ok = await run(() => renameModel(model.id, next))
    if (ok) onRenamed(model.id, next)
  }
  const ttl = model.ttl_seconds ?? 0
  const ttlOpts = ttlChoices(ttl)
  const park = parkMode(model.park)
  const save = (body: Record<string, unknown>) => run(() => saveModelSettings(model.id, body))
  const savePriority = () => {
    const n = Number(priority)
    if (!Number.isInteger(n) || n < -1000000 || n > 1000000) {
      setError("Priority must be a whole number between -1000000 and 1000000")
      return
    }
    if (n !== (model.priority ?? 0)) void save({ priority: n })
  }
  return (
    <div className="flex flex-col gap-4">
      <div className="flex flex-wrap items-baseline gap-x-2 gap-y-1">
        <h2 className="text-base font-semibold tracking-tight">{model.id}</h2>
        <span className="text-xs text-muted-foreground">{fTtl(ttl) === "Never" ? "stays loaded" : `unloads after ${fTtl(ttl)} idle`}</span>
      </div>
      <div className="flex flex-col divide-y divide-border rounded-xl border bg-card px-4">
        <Row label="Model ID" hint="Renaming updates pool and group references; the old id stays as an alias">
          <div className="flex items-center gap-1.5">
            <Input value={name} onChange={(e) => setName(e.target.value)} onKeyDown={(e) => { if (e.key === "Enter") void saveName() }}
              className="h-8 w-56 font-mono text-xs" disabled={busy} aria-label="Model ID" />
            <Button variant="outline" size="sm" disabled={busy || !name.trim() || name.trim() === model.id} onClick={() => void saveName()}>Rename</Button>
          </div>
        </Row>
        <Row label="Unload after idle" hint="Unload or park after this long with no requests">
          <ToggleGroup value={[String(ttl)]} onValueChange={(v) => { if (v.length) void save({ ttl_seconds: Number(v[v.length - 1]) }) }} variant="outline" size="sm">
            {ttlOpts.map(([s, label]) => (
              <ToggleGroupItem key={s} value={String(s)} className="num px-2.5 text-xs" disabled={busy}>{label}</ToggleGroupItem>
            ))}
          </ToggleGroup>
        </Row>
        <Row label="When idle" hint="Unload frees VRAM completely; parking keeps a restorable copy">
          <ToggleGroup value={[park]} onValueChange={(v) => { if (v.length) void save({ park: v[v.length - 1] }) }} variant="outline" size="sm">
            {PARK_CHOICES.map(([value, label]) => (
              <ToggleGroupItem key={value} value={value} className="px-2.5 text-xs" disabled={busy}>{label}</ToggleGroupItem>
            ))}
          </ToggleGroup>
        </Row>
        <Row label="Pin in VRAM" hint="Never evict or unload on idle">
          <Switch checked={!!model.pinned} disabled={busy} onCheckedChange={(on) => void save({ pin: on })} />
        </Row>
        <Row label="Priority" hint="Higher keeps VRAM and takes flexible memory from lower priorities">
          <Input value={priority} onChange={(e) => setPriority(e.target.value)} onBlur={savePriority}
            onKeyDown={(e) => { if (e.key === "Enter") (e.target as HTMLInputElement).blur() }}
            inputMode="numeric" className="num h-8 w-24 text-right" disabled={busy} aria-label="Priority" />
        </Row>
      </div>
      <SaveError error={error} />
    </div>
  )
}

function FleetSettings({ fleet }: { fleet: Fleet | null }) {
  const { busy, error, run } = useAction()
  const s = fleet?.settings
  if (!s) return <div className="text-sm text-muted-foreground">Waiting for the fleet…</div>
  const ttl = s.default_ttl_seconds ?? 0
  const ttlOpts = ttlChoices(ttl)
  const park = s.default_park ?? ""
  const save = (body: Record<string, unknown>) => run(() => saveFleetSettings(body))
  const onNumber = (key: string) => (n: number) => save({ [key]: n })
  return (
    <div className="flex flex-col gap-4">
      <div>
        <h2 className="text-base font-semibold tracking-tight">Fleet defaults</h2>
        <p className="text-xs text-muted-foreground">Inherited by models without their own setting.</p>
      </div>
      <div className="flex flex-col divide-y divide-border rounded-xl border bg-card px-4">
        <Row label="Default unload timeout" hint="Idle timeout for models that do not set their own">
          <ToggleGroup value={[String(ttl)]} onValueChange={(v) => { if (v.length) void save({ default_ttl_seconds: Number(v[v.length - 1]) }) }} variant="outline" size="sm">
            {ttlOpts.map(([sec, label]) => (
              <ToggleGroupItem key={sec} value={String(sec)} className="num px-2.5 text-xs" disabled={busy}>{label}</ToggleGroupItem>
            ))}
          </ToggleGroup>
        </Row>
        <Row label="Default when idle" hint="Unload or park an idle model by default">
          <ToggleGroup value={park ? [park] : []} onValueChange={(v) => { if (v.length) void save({ default_park: v[v.length - 1] }) }} variant="outline" size="sm">
            {PARK_CHOICES.map(([value, label]) => (
              <ToggleGroupItem key={value} value={value} className="px-2.5 text-xs" disabled={busy}>{label}</ToggleGroupItem>
            ))}
          </ToggleGroup>
        </Row>
      </div>
      <div>
        <h2 className="text-base font-semibold tracking-tight">Scheduler</h2>
        <p className="text-xs text-muted-foreground">How the fleet swaps models and drains requests.</p>
      </div>
      <div className="flex flex-col divide-y divide-border rounded-xl border bg-card px-4">
        <Row label="Swap hold" hint="Keep a busy model resident before swapping, up to this long (0 = no hold)">
          <NumberSetting label="Swap hold" value={s.swap_hold_seconds ?? 0} unit="s" onSave={onNumber("swap_hold_seconds")} />
        </Row>
        <Row label="Drain timeout" hint="How long an evicted model may finish in-flight requests">
          <NumberSetting label="Drain timeout" value={s.drain_timeout_seconds ?? 30} unit="s" onSave={onNumber("drain_timeout_seconds")} />
        </Row>
      </div>
      <SaveError error={error} />
    </div>
  )
}

/** The settings modal: fleet defaults and scheduler on one page, each model's policy on its own. */
export function SettingsDialog({ open, onOpenChange, fleet, onRenamed }: { open: boolean; onOpenChange: (v: boolean) => void; fleet: Fleet | null; onRenamed?: (oldName: string, newName: string) => void }) {
  const models = (fleet?.models ?? []).filter((m) => !m.virtual && !m.adapter)
  const [section, setSection] = useState("fleet")
  const active = section === "fleet" ? null : models.find((m) => m.id === section)
  const handleRenamed = (oldName: string, newName: string) => {
    setSection(newName)
    onRenamed?.(oldName, newName)
  }
  const navClass = (on: boolean) => cn(
    "w-full rounded-lg px-2.5 py-1.5 text-left text-sm transition-colors outline-none focus-visible:ring-2 focus-visible:ring-ring/50",
    on ? "bg-accent font-medium text-accent-foreground" : "text-muted-foreground hover:bg-muted hover:text-foreground",
  )
  return (
    <Dialog open={open} onOpenChange={onOpenChange}>
      <DialogContent showCloseButton={true} className="gap-0 overflow-hidden p-0 sm:max-w-3xl">
        <DialogHeader className="sr-only">
          <DialogTitle>Settings</DialogTitle>
          <DialogDescription>Radiance fleet settings, saved to radiance.yaml</DialogDescription>
        </DialogHeader>
        <div className="flex h-[min(78vh,620px)] min-h-0">
          <aside className="flex w-48 shrink-0 flex-col gap-0.5 overflow-y-auto border-r bg-muted/25 p-3">
            <button className={navClass(section === "fleet")} onClick={() => setSection("fleet")}>Fleet defaults</button>
            <div className="mt-4 px-2.5 pb-1 text-xs font-medium text-muted-foreground">Models</div>
            {models.map((m) => (
              <button key={m.id} className={cn(navClass(section === m.id), "flex items-center gap-2")} onClick={() => setSection(m.id)}>
                <i className="size-1.5 shrink-0 rounded-full" style={{ background: m.state === "resident" ? "var(--ok)" : m.state === "parked" ? "var(--series-1)" : "var(--idle)" }} />
                <span className="truncate">{m.id}</span>
              </button>
            ))}
          </aside>
          <section className="min-w-0 flex-1 overflow-y-auto p-5 pr-8">
            {active ? <ModelSettings model={active} onRenamed={handleRenamed} /> : <FleetSettings fleet={fleet} />}
            <p className="mt-5 text-xs text-muted-foreground">Changes are written to <span className="font-mono">radiance.yaml</span> and applied immediately.</p>
          </section>
        </div>
      </DialogContent>
    </Dialog>
  )
}
