// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// The installer's window: one screen at a time. The pedal is found and sent to its bootloader over Web MIDI; the rest is
// asked of main.js (window.installer).
"use strict";
const $ = (id) => document.getElementById(id), api = window.installer;
const SOFT_KEY = [0xF0, 0x22, 0x24, 0x35, 0x7D, 0xF7];
const wait = (ms) => new Promise((ok) => setTimeout(ok, ms));
const WAIT = window.WAIT = { look: 700, help: 9000, boot: 20000, back: 40000, retry: 10000 };      // (the tests shorten them)

let lang = localStorage.getItem("lang") || (navigator.language.startsWith("es") ? "es" : "en");
const tr = (key, ...args) => TEXT[lang][key].replace(/\{(\d)\}/g, (_, i) => args[i]);
const st = { screen: "welcome", task: "install", pedal: null, info: null, pick: null, phase: null, pct: 0, ask: null, admin: false, stay: false };
let midi = null, midiError = "", round = 0;

// el("p.dim", "text", child, ...); buttons take their action
function el(what, ...inside) {
  const [tag, ...classes] = what.split("."), e = document.createElement(tag);
  if (classes.length) e.className = classes.join(" ");
  e.append(...inside.filter((x) => x !== null && x !== undefined && x !== false));
  return e;
}
const button = (key, action, kind = "") => { const b = el("button" + (kind && "." + kind), tr(key)); b.dataset.key = key; b.onclick = action; return b; };
const list = (...keys) => el("ul.list", ...keys.map((k) => el("li", tr(k))));
const card = (kind, title, ...inside) => el("div.card" + (kind && "." + kind), el("strong", title), ...inside);

// ---- the pedal over MIDI ----
// what a port's name says -> { kind: "factory" | "ours" | "ultrarig" | "unsupported", model }, or null: not a Tank
function pedalOf(name) {
  let m;
  if ((m = /tank-?([gb])\b.*ultrarig/i.exec(name))) return { kind: "ultrarig", model: m[1].toUpperCase() };
  if ((m = /TANK-([GB])v2/i.exec(name))) return { kind: "factory", model: m[1].toUpperCase() };
  if ((m = /Tank-([GB]) (?:FX|Probe|Passthrough)/.exec(name))) return { kind: "ours", model: m[1] };
  return /tank-?[gb]/i.test(name) ? { kind: "unsupported", model: null } : null;
}

async function pedals() {
  if (!midi) {
    try { midi = await navigator.requestMIDIAccess({ sysex: true }); midiError = ""; } catch (e) { midiError = e.message; return []; }
  }
  return [...midi.outputs.values()].filter((o) => o.state === "connected").map((o) => ({ ...pedalOf(o.name), name: o.name, output: o })).filter((p) => p.kind);
}

// -> { state: "none" | "several" | "boot" | a kind of pedalOf, pedal }
async function look() {
  const [found, boot] = [await pedals(), await api.bootloader()];
  if (found.length + boot > 1) return { state: "several" };
  if (boot) return { state: "boot" };
  return found.length ? { state: found[0].kind, pedal: found[0] } : { state: "none" };
}

async function until(ms, test) {
  for (const end = Date.now() + ms; ;) {
    const r = await test();
    if (r || Date.now() > end) return r;
    await wait(WAIT.look / 2);
  }
}

async function enterBootloader(pedal) {
  if (await api.bootloader()) return null;
  try {
    await pedal.output.open();
    pedal.output.send(SOFT_KEY);
  } catch { return "midi"; }
  await wait(300);
  pedal.output.close().catch(() => {});
  return await until(WAIT.boot, () => api.bootloader()) ? null : "noboot";
}

// ---- the work ----
const go = (screen, more = {}) => { round++; Object.assign(st, { screen, stay: false }, more); draw(true); if (screen === "connect") watch(round); };

async function watch(mine) {
  const since = Date.now();
  let last = "";
  while (round === mine) {
    const f = await look();
    if (round !== mine) return;
    const slow = f.state === "none" && Date.now() - since > WAIT.help, key = JSON.stringify([f.state, f.pedal && f.pedal.name, slow, midiError]);
    if (key !== last) { last = key; Object.assign(st, { found: f, slow }); draw(); }
    await wait(WAIT.look);
  }
}

async function work() {
  const { task } = st;
  if (st.found.pedal) st.pedal = st.found.pedal;
  go("work", { phase: "boot", pct: 0, ask: null, admin: false });
  let r;
  const failed = st.found.state === "boot" ? null : await enterBootloader(st.pedal);
  // from here on a retry goes straight on: the pedal is in its bootloader
  if (failed) r = { code: failed, error: "" };
  else r = await api.job({ task, backup: st.pick, expect: st.pedal && st.pedal.model });
  if (r.code) { go("error", { error: r }); return; }
  Object.assign(st, { phase: "restart", pct: 0 });
  draw();
  const kind = task === "restore" ? "factory" : r.ok.same ? null : "ours";
  const back = await until(WAIT.back, async () => (await pedals()).some((p) => p.model === r.ok.model && (!kind || p.kind === kind)));
  st.info.backups = await api.backups();
  go("done", { result: r.ok, back });
}

async function retry() {
  // the pedal may still be on its way back from the bootloader
  for (const b of document.querySelectorAll("#view button")) b.disabled = true;
  let f;
  await until(WAIT.retry, async () => (f = await look()).state !== "none");
  if (f.state === "none" || f.state === "several" || f.state === "ultrarig" || f.state === "unsupported") { go("connect", { found: f }); return; }
  st.found = f;
  work();
}
const answer = (value) => { st.ask = null; draw(); api.answer(value); };

const PHASE = { helper: "boot", open: "boot", read: "read", save: "read", write: "write", restart: "restart" };
api.onstep(({ step, fraction }) => {
  const phase = PHASE[step], fresh = phase !== st.phase || st.admin !== (step === "helper");
  Object.assign(st, { phase, pct: fraction, admin: step === "helper" });
  if (fresh) draw(); else showProgress();
});
api.onask((a) => { st.ask = a; draw(true); });
api.onstay(() => { st.stay = true; draw(); });

function showProgress() {
  const p = document.querySelector("progress");
  if (!p) return;
  p.value = st.pct;
  document.querySelector(".pct").textContent = Math.floor(st.pct * 100) + " %";
}

// ---- the screens ----
const adminNote = () => { const k = { win32: "admin_win", darwin: "admin_mac" }[st.info.platform]; return k ? el("p.dim", tr(k)) : null; };
const buttons = (...b) => el("div.buttons", ...b);
const home = () => go("welcome", { task: "install", pedal: null, pick: null });
const factoryBackups = () => st.info.backups.filter((b) => b.kind === "factory" && (!st.found.pedal || b.model === st.found.pedal.model));

const screens = {
  welcome: () => [
    el("h2", tr("welcome")), el("p", tr("welcome_text")), el("p", tr("before")),
    list("before_cable", "before_volume", "before_midi", "before_one"),
    el("p.dim", tr("unofficial")),
    buttons(button("start", () => go("connect", { task: "install", found: { state: "none" }, slow: false }), "primary"),
            button("to_factory", () => go("connect", { task: "restore", found: { state: "none" }, slow: false }), "link")),
  ],

  connect() {
    const { state, pedal } = st.found, lamp = (kind, title, text) =>
      el("div.card.found", el("i.lamp." + kind), el("div", el("strong", title), el("p.dim", text)));
    const ready = state === "factory" || state === "ours" || state === "boot", out = [el("h2", tr("connect"))];
    if (midiError && !ready) out.push(card("bad", tr("no_midi"), el("p.dim", midiError)));
    if (state === "none") {
      out.push(lamp("look", tr("looking"), tr("looking_text")));
      if (st.slow) out.push(card("", tr("not_found"), list("not_found_cable", "not_found_port", "not_found_busy")));
    } else if (state === "boot") out.push(lamp("on", tr("in_boot"), tr("in_boot_text")));
    else if (state === "several") out.push(lamp("warn", tr("several"), tr("several_text")));
    else if (state === "ultrarig") out.push(lamp("warn", tr("ultrarig"), tr("ultrarig_text")));
    else if (state === "unsupported") out.push(lamp("warn", tr("unsupported"), tr("unsupported_text", pedal.name)));
    else out.push(lamp("on", `Tank-${pedal.model} v2`, tr(state === "factory" ? "runs_factory" : st.task === "restore" ? "runs_ours_restore" : "runs_ours")));
    const b = button(st.task === "restore" ? "next" : state === "ours" ? "update" : "install",
                     () => { if (st.task === "restore") go("restore", { pick: null, badFile: false }); else work(); }, "primary");
    b.disabled = !ready;
    out.push(ready && st.task === "install" ? adminNote() : null, buttons(b, button("back", home)));
    return out;
  },

  restore() {
    const have = factoryBackups(), out = [el("h2", tr("restore")), el("p", tr("restore_text"))];
    if (!have.some((b) => b.id === st.pick)) st.pick = have.length === 1 ? have[0].id : null;
    if (!have.length) out.push(card("", tr("no_backups"), el("p.dim", tr("no_backups_text"))));
    for (const b of have) {
      const i = el("input");
      Object.assign(i, { type: "radio", name: "backup", checked: b.id === st.pick, onchange: () => { st.pick = b.id; draw(); } });
      out.push(el("label.pick", i, el("span", tr("backup_factory", b.model, b.version), el("small", new Date(b.date).toLocaleString(lang), " · ", b.name))));
    }
    if (st.badFile) out.push(card("bad", tr("bad_backup")));
    const add = async () => {
      const r = await api.addBackup();
      if (r.cancelled) return;
      st.info.backups = await api.backups();
      Object.assign(st, { badFile: !r.ok, pick: r.id || st.pick });
      draw();
    };
    const b = button("do_restore", work, "primary");
    b.disabled = !st.pick;
    out.push(st.pick && adminNote(), buttons(b, button("add_backup", add), button("back", () => go("connect"))));
    return out;
  },

  work() {
    const names = ["boot", "read", "write", "restart"], now = names.indexOf(st.phase);
    const out = [el("h2", tr(st.task === "restore" ? "working_restore" : "working")), el("p", tr("keep"))];
    out.push(el("ul.phases", ...names.map((n, i) => {
      const li = el("li" + (i < now ? ".done" : i === now ? ".now" : ""), el("span", tr("ph_" + n)));
      if (i === now && (n === "read" || n === "write")) {
        const p = el("progress");
        p.max = 1;
        p.setAttribute("aria-label", tr("ph_" + n));
        li.append(el("span.pct"), p);
      }
      return li;
    })));
    if (st.admin && st.info.platform !== "linux") out.push(card("", tr("waiting_admin"), adminNote()));
    if (st.stay) out.push(card("warn", tr("stay")));
    const q = st.ask && st.ask.question;
    if (q === "no-factory") out.push(card("warn", tr("ask_factory"), el("p", tr("ask_factory_text"))), buttons(button("ask_go", () => answer(true)), button("ask_stop", () => answer(false), "primary")));
    if (q === "which") {
      const which = (m) => { const b = el("button", `Tank-${m} v2`); b.onclick = () => answer(m); return b; };
      out.push(card("warn", tr("ask_which"), el("p", tr("ask_which_text"))), buttons(which("G"), which("B"), button("ask_stop", () => answer(null))));
    }
    if (q === "retry") {
      out.push(card("bad", tr("ask_retry"), el("p", tr("ask_retry_text")), el("p.dim", st.ask.details.message)),
               buttons(button("write_again", () => answer(true), "primary"), button("give_up", () => answer(false))));
    }
    return out;
  },

  done() {
    const r = st.result, key = !st.back ? "done_silent" : st.task === "restore" ? "done_factory" : r.same ? "done_same" : "done";
    const factory = st.info.backups.find((b) => b.name === r.saved && b.kind === "factory");
    return [
      el("h2", tr(key)), el("p", tr(key + "_text", r.model)),
      factory && st.task === "install" ? card("", tr("saved", factory.name), el("p.dim", tr("keep_backup"))) : null,
      buttons(st.task === "install" ? button("open_editor", () => api.link("editor"), "primary") : null, button("show_folder", () => api.showFolder()),
              button("start_over", home), button("close", () => window.close(), "link")),
    ];
  },

  error() {
    const { code, error } = st.error, key = "e_" + code, out = [];
    if (code === "access" && st.info.platform === "linux") {
      const allow = async () => { const r = await api.allowLinux(); if (r.ok) retry(); else { st.command = r.command; draw(); } };
      out.push(el("h2", tr("linux")), el("p", tr("linux_text")));
      if (st.command) out.push(card("warn", tr("linux_manual"), el("code", st.command)));
      out.push(buttons(st.command ? button("retry", retry, "primary") : button("linux_do", allow, "primary"), button("start_over", home)));
      return out;
    }
    out.push(el("h2", tr("err")), card("bad", tr(key in TEXT[lang] ? key : "e_internal")));
    if (code !== "unfinished") {
      const stuck = ["denied", "access", "helper", "several", "chip", "busy"].includes(code);      // (it stays in install mode)
      out.push(el("p", tr("untouched") + (stuck ? " " + tr("unplug") : "")));
    }
    if (error) out.push(el("details", el("summary", tr("details")), el("p", `${code}: ${error}`)));
    out.push(buttons(button("retry", retry, "primary"), button("start_over", home)));
    return out;
  },
};

function draw(moved = false) {
  if (!st.info) return;
  document.documentElement.lang = lang;
  const at = { welcome: 0, connect: 1, restore: 1, work: 2, error: 2, done: 3 }[st.screen];
  $("steps").replaceChildren(...["step_prepare", "step_connect", st.task === "restore" ? "step_work_restore" : "step_work", "step_done"].map((k, i) => {
    const li = el("li" + (i < at || st.screen === "done" ? ".done" : ""), tr(k));
    if (i === at) li.setAttribute("aria-current", "step");
    return li;
  }));
  $("version").textContent = tr("firmware_of", st.info.version.split("-").reverse().join("/"));
  $("view").replaceChildren(...screens[st.screen]().filter(Boolean));
  if (st.screen === "work") showProgress();
  if (moved) $("view").focus();
}

$("lang").value = lang;
$("lang").onchange = (e) => { lang = e.target.value; localStorage.setItem("lang", lang); draw(); };
api.info().then((info) => { st.info = info; draw(); });
