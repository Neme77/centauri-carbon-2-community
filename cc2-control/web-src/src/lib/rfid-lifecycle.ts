import { request } from './api'
import { store } from './store'

type Lifecycle = {
  installed: boolean
  metadata_valid: boolean
  phase: number
  generation?: number
  app_binding_sha256?: string
  busy: boolean
  result?: number
  reboot_required: boolean
  recovery_required: boolean
  rfid_isolated?: boolean
  reconcile_available?: boolean
  reconcile_pending?: boolean
  retry_required: boolean
  activation_requested: boolean
}
export const rfidLifecycle = store<{ data: Lifecycle | null }>({ data: null })

// Phase 5 is a host record. It can survive a restore performed outside CC2.
// This key is only a freshness check for UI operations, never proof of a flash.
export function rfidHostRecord(data: Lifecycle | null) {
  if (
    data?.installed !== true ||
    data.metadata_valid !== true ||
    data.phase !== 5 ||
    data.result !== 0 ||
    data.busy !== false ||
    data.reboot_required !== false ||
    data.recovery_required !== false ||
    data.retry_required !== false ||
    data.activation_requested !== false ||
    !Number.isSafeInteger(data.generation) ||
    (data.generation ?? 0) <= 0 ||
    typeof data.app_binding_sha256 !== 'string' ||
    !/^[0-9a-f]{64}$/.test(data.app_binding_sha256)
  )
    return null
  return JSON.stringify([data.app_binding_sha256, data.generation])
}

let pending: Promise<void> | null = null
export function refreshRfidLifecycle() {
  if (!pending)
    pending = request('/api/rfid/lifecycle')
      .then(data => rfidLifecycle.set({ data }))
      .catch(() => rfidLifecycle.set({ data: null }))
      .finally(() => {
        pending = null
      })
  return pending
}

export const rfidRebootRequired = (state: Lifecycle | null) =>
  Boolean(state?.installed && state.metadata_valid && state.reboot_required && !state.busy && !state.recovery_required)
