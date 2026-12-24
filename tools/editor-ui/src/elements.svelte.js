// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// TOTEMui's Encoder, Fader, Switch and Meter as elements the editor's page can write in its HTML:
//   <tt-knob>, <tt-fader>, <tt-switch>, <tt-meter>, with the attributes label, min, max, value (and checked, peak, threshold)
// and the same names as properties. An "input" event on the element when the hand moves it, never when the page does.
import { flushSync, mount, unmount } from 'svelte'
import Control from './Control.svelte'

const NUMBERS = ['min', 'max', 'value', 'peak', 'threshold']

class Totem extends HTMLElement {
  p = $state({ label: '', text: '', min: 0, max: 100, value: 0, peak: null, threshold: null })

  constructor() {
    super()
    // (the range inside a fader has its own: only this element's goes out)
    this.addEventListener('input', (e) => { if (e.target !== this) e.stopImmediatePropagation() })
  }
  connectedCallback() {
    if (this.made) return
    if (!this.read) {
      this.read = true
      if (this.hasAttribute('label')) this.p.label = this.getAttribute('label')
      for (const n of NUMBERS) if (this.hasAttribute(n)) this.p[n] = Number(this.getAttribute(n))
      if (this.hasAttribute('checked')) this.p.value = 1
    }
    this.made = mount(Control, { target: this, props: { kind: this.localName.slice(3), p: this.p, host: this } })
    flushSync()
  }
  disconnectedCallback() { const m = this.made; this.made = null; if (m) unmount(m) }

  moved(v) {
    if (v === this.p.value) return
    this.p.value = v
    this.dispatchEvent(new Event('input', { bubbles: true }))
  }
  get checked() { return !!this.p.value }
  set checked(v) { this.p.value = v ? 1 : 0 }
}
for (const n of ['label', 'text', ...NUMBERS])
  Object.defineProperty(Totem.prototype, n, { get() { return this.p[n] }, set(v) { if (this.p[n] !== v) this.p[n] = v } })

// the encoder, with the editor's own drag: up or down only, the whole turn in 180 px, five
// times finer with Shift; and the wheel once it has the focus (or scrolling the page over it would change the sound)
class Knob extends Totem {
  constructor() {
    super()
    this.addEventListener('wheel', (e) => {
      if (!this.contains(document.activeElement)) return
      e.preventDefault()
      this.by(-Math.sign(e.deltaY) * Math.max(1, Math.round((this.p.max - this.p.min) / (e.shiftKey ? 500 : 50))))
    }, { passive: false })
  }
  by(d) { this.moved(Math.max(this.p.min, Math.min(this.p.max, Math.round(this.p.value + d)))) }
  key(e) {
    if (e.key !== 'PageUp' && e.key !== 'PageDown') return
    e.preventDefault()
    this.by((e.key === 'PageUp' ? 1 : -1) * Math.max(1, Math.round((this.p.max - this.p.min) / 10)))
  }
  grab(e) {
    if (e.button || this.held) return
    e.preventDefault()                                       // (TOTEMui's own drag stays out)
    const dial = e.currentTarget, end = (x) => {
      if (x.pointerId !== this.held?.id) return
      this.held = null; this.classList.remove('held')
      for (const n of ['pointerup', 'pointercancel', 'lostpointercapture']) dial.removeEventListener(n, end)
    }
    dial.focus({ focusVisible: false, preventScroll: true }); dial.setPointerCapture(e.pointerId)
    this.held = { id: e.pointerId, y: e.clientY, at: this.p.value }
    this.classList.add('held')
    for (const n of ['pointerup', 'pointercancel', 'lostpointercapture']) dial.addEventListener(n, end)
  }
  drag(e) {
    const h = this.held, { min, max } = this.p
    if (h?.id !== e.pointerId) return
    h.at = Math.max(min, Math.min(max, h.at + (h.y - e.clientY) * (max - min) / (e.shiftKey ? 900 : 180)))
    h.y = e.clientY
    this.moved(Math.round(h.at))
  }
}

customElements.define('tt-knob', Knob)
for (const n of ['tt-fader', 'tt-switch', 'tt-meter']) customElements.define(n, class extends Totem {})
