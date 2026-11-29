import { request } from './api'
import { store } from './store'

type Lifecycle = {
  installed: boolean
  metadata_valid: boolean
  phase: number
  cancel_generation?: string
  host_restore_blocked?: boolean
  host_restore_incomplete?: boolean
  busy: boolean
  result?: number
  reboot_required: boolean
  recovery_required: boolean
  retry_required: boolean
  activation_requested: boolean
}
export const rfidLifecycle = store<{ data: Lifecycle | null }>({ data: null })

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

export const rfidHostRestoreFailed = (state: Lifecycle | null) =>
  Boolean(
    state?.installed &&
      state.metadata_valid &&
      state.phase === 9 &&
      !state.busy &&
      (state.host_restore_blocked ||
        state.host_restore_incomplete ||
        (state.result === 1 && (state.host_restore_incomplete === undefined || !state.reboot_required)))
  )

export const rfidRebootRequired = (state: Lifecycle | null) =>
  Boolean(
    state?.installed &&
      state.metadata_valid &&
      state.reboot_required &&
      !state.busy &&
      !state.recovery_required &&
      !rfidHostRestoreFailed(state)
  )
