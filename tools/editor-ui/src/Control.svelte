<!-- SPDX-License-Identifier: MPL-2.0
     Copyright (C) 2026 tankg-fw contributors
     One TOTEMui component for the element that holds it (elements.js): what it shows is in p, what the hand does goes to host. -->
<script>
  import { Encoder, Fader, Meter, Switch } from '@totemui/svelte'

  let { kind, p, host } = $props()
  const label = $derived(p.label || kind)
  const moved = (v) => host.moved(v)
</script>

{#if kind === 'knob'}
  <Encoder {label} min={p.min} max={p.max} bind:value={() => p.value, moved}
    aria-valuetext={p.text || undefined}
    onpointerdown={(e) => host.grab(e)} onpointermove={(e) => host.drag(e)} onkeydown={(e) => host.key(e)} />
{:else if kind === 'fader'}
  <Fader {label} min={p.min} max={p.max} bind:value={() => p.value, moved} aria-valuetext={p.text || undefined} />
{:else if kind === 'switch'}
  <Switch {label} bind:checked={() => !!p.value, (v) => moved(v ? 1 : 0)} />
{:else if kind === 'meter'}
  <Meter aria-label={label} min={p.min} max={p.max} value={p.value} fill="segmented"
    om={{ scale: false, peak: p.peak ?? undefined, threshold: p.threshold ?? undefined }} />
{/if}
