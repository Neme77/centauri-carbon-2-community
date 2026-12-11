import { post } from '@/lib/api'

// Without internet the printer clock starts at 1970 on every boot, and files uploaded then get a 1970 date (the Files
// page cannot order them). The browser knows the time: when GET /api/health (polled every 30 s by the page) reports
// "clock_valid": false, CC2 Control sets the printer clock from it (POST /api/clock, see src/clock_sync.h), only when
// the printer clock is clearly wrong, the time is plausible and the printer is idle. A printer whose clock is right
// (or an older CC2 Control without the field) never gets a request, so a page that only looks writes nothing.
// While the printer refuses because it is busy the page asks again, at most every five minutes; a refusal of the time
// itself (this browser's clock is wrong too) or a CC2 Control without the route ends it for this page.
export const CLOCK_RETRY_INTERVAL = 5 * 60_000

let last = -Infinity
let given_up = false
let sending = false
export async function syncPrinterClock(health: any) {
  if (health?.clock_valid !== false || given_up || sending) return
  if (performance.now() - last < CLOCK_RETRY_INTERVAL) return
  last = performance.now()
  sending = true
  try {
    await post('/api/clock', String(Date.now()))
  } catch (e: any) {
    if (e?.status === 400 || e?.status === 404) given_up = true
  } finally {
    sending = false
  }
}
