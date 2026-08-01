// Mirrors the bit values in firmware/target/hosted/wasm/button-wasm.c's
// keydown/keyup map -- button_read_device() reads whatever is OR'd into
// window.Module.__btn, keyboard and on-screen touch alike. Keep these two
// in sync by hand; there is no shared source of truth between C and TS.
export const BTN_UP = 0x01
export const BTN_DOWN = 0x02
export const BTN_LEFT = 0x04
export const BTN_RIGHT = 0x08
export const BTN_SELECT = 0x10
export const BTN_MENU = 0x20
export const BTN_BACK = 0x40
export const BTN_USER = 0x80 // play/pause
export const BTN_POWER = 0x100

export function pressButton(bit: number) {
  const m = window.Module
  if (m) m.__btn |= bit
}

export function releaseButton(bit: number) {
  const m = window.Module
  if (m) m.__btn &= ~bit
}
