// Model actions and settings: the small write side of the dashboard. Both edit the process's
// radiance.yaml through the admin routes, so what is saved here survives restarts and reboots.
import { useCallback, useState } from "react"
import { api, type FleetModel } from "./api"

export const TTL_PRESETS: [number, string][] = [[0, "Never"], [900, "15m"], [1800, "30m"], [3600, "1h"], [7200, "2h"]]
export const PARK_CHOICES: [string, string][] = [["unload", "Unload"], ["ram", "Park in RAM"], ["disk", "Park to disk"]]

/** A duration in seconds as the presets and hints show it. */
export function fTtl(s: number | undefined | null): string {
  if (s === undefined || s === null) return "–"
  if (s <= 0) return "Never"
  if (s % 3600 === 0) return `${s / 3600}h`
  if (s % 60 === 0) return `${s / 60}m`
  return `${s}s`
}

/** The park mode a model reports (`park.ram`: never/unload, required/ram, allowed/disk). */
export function parkMode(park: FleetModel["park"] | undefined): string {
  const r = park?.ram
  return r === "required" ? "ram" : r === "allowed" ? "disk" : "unload"
}

/** The choices for a timeout toggle, adding the current value when it is not a preset. */
export function ttlChoices(current: number | undefined): [number, string][] {
  const cur = current ?? 0
  const out = [...TTL_PRESETS]
  if (!out.some(([s]) => s === cur)) {
    out.push([cur, fTtl(cur)])
    out.sort((a, b) => a[0] - b[0])
  }
  return out
}

export async function modelAction(model: string, action: "load" | "unload" | "park" | "pin" | "unpin"): Promise<unknown> {
  const wait = action === "load" ? "?wait=0" : ""
  return api(`admin/models/${encodeURIComponent(model)}/${action}${wait}`, { method: "POST" })
}

export async function saveModelSettings(model: string, body: Record<string, unknown>): Promise<unknown> {
  return api(`admin/models/${encodeURIComponent(model)}/settings`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  })
}

export async function renameModel(model: string, name: string): Promise<unknown> {
  return api(`admin/models/${encodeURIComponent(model)}/rename`, {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify({ name }),
  })
}

export async function saveFleetSettings(body: Record<string, unknown>): Promise<unknown> {
  return api("admin/settings", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(body),
  })
}

/** One in-flight write's busy and error state, shared by the small controls. */
export function useAction() {
  const [busy, setBusy] = useState(false)
  const [error, setError] = useState<string | null>(null)
  const run = useCallback(async (fn: () => Promise<unknown>): Promise<boolean> => {
    setBusy(true)
    setError(null)
    try {
      await fn()
      return true
    } catch (e) {
      setError(e instanceof Error ? e.message : String(e))
      return false
    } finally {
      setBusy(false)
    }
  }, [])
  return { busy, error, setError, run }
}
