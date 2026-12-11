import { post } from '@/lib/api'
import { poll } from '@/lib/poll'

// Without internet the printer clock starts at 1970 on every boot, and files uploaded then get a 1970 date (the Files
// page cannot order them). The browser knows the time: CC2 Control sets the printer clock from it (POST /api/clock, see
// src/clock_sync.h), only when the printer clock is clearly wrong, the time is plausible and the printer is idle.
// While the printer is busy the page asks again every few minutes; the first "valid" or "set" answer ends it, and so
// does a refusal of the time itself (this browser's clock is then wrong too).
export const CLOCK_RETRY_INTERVAL = 5 * 60_000

let stop: (() => void) | undefined
export async function syncPrinterClock() {
  try {
    const reply = await post('/api/clock', String(Date.now()))
    if (reply?.clock === 'valid' || reply?.clock === 'set') stop?.()
  } catch (e: any) {
    if (e?.status === 400 || e?.status === 404) stop?.()
  }
}

export function startClockSync() {
  stop = poll(syncPrinterClock, CLOCK_RETRY_INTERVAL)
}
