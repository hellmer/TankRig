// SPDX-License-Identifier: MPL-2.0
// Copyright (C) 2026 tankg-fw contributors
// Builds the TOTEMui components (src/) and puts them in tools/editor/index.html, between its "totem" marks, so that the page
// stays one file that works with no network. --check: only says whether the page has the current ones.
//   npm ci && npm run build
import { build } from 'esbuild'
import { readFileSync, writeFileSync } from 'node:fs'
import { compile, compileModule } from 'svelte/compiler'

const here = (p) => new URL(p, import.meta.url), page = here('../editor/index.html')
const styles = []
const svelte = {
  name: 'svelte',
  setup(b) {
    b.onLoad({ filter: /\.svelte$/ }, ({ path }) => {
      const { js, css } = compile(readFileSync(path, 'utf8'), { filename: path, generate: 'client', css: 'external', dev: false })
      if (css) styles.push([path, css.code])
      return { contents: js.code, loader: 'js' }
    })
    // (written into url("…"): with no double quotes nor what a URL cannot carry)
    b.onLoad({ filter: /\.svg$/ }, ({ path }) => ({ loader: 'text', contents: 'data:image/svg+xml,' + readFileSync(path, 'utf8')
      .replace(/\s+/g, ' ').replace(/ id="[^"]*"/g, '').replace(/"/g, "'").replace(/[%#<>]/g, encodeURIComponent).trim() }))
    b.onLoad({ filter: /\.svelte\.js$/ }, ({ path }) => ({ contents: compileModule(readFileSync(path, 'utf8'), { filename: path, generate: 'client', dev: false }).js.code, loader: 'js' }))
  }
}
const common = { bundle: true, write: false, minify: true, legalComments: 'none', target: 'es2022', loader: { '.woff2': 'dataurl' }, conditions: ['svelte', 'production'], logLevel: 'warning', absWorkingDir: here('.').pathname }
const js = await build({ ...common, entryPoints: ['src/elements.svelte.js'], format: 'iife', plugins: [svelte], metafile: true })
// the styles of the components that made it into the bundle, and the theme (its font inside)
const used = Object.entries(Object.values(js.metafile.outputs)[0].inputs).filter(([, x]) => x.bytesInOutput > 0).map(([f]) => f)
const own = styles.filter(([f]) => used.some((u) => f.endsWith(u.replace(/^(\.\.\/)+/, '/')))).sort(([a], [b]) => a < b ? -1 : 1).map(([, c]) => c).join('\n')
const css = await build({ ...common, stdin: { contents: `@import '@totemui/svelte/theme.css';\n${own}`, loader: 'css', resolveDir: here('.').pathname } })

const text = (r) => r.outputFiles[0].text.trim()
const script = text(js).replace(/<\/(script)/gi, '<\\/$1')
let html = readFileSync(page, 'utf8')
const put = (name, body) => {
  const re = new RegExp(`(/\\* totem:${name}[^\\n]*\\*/\\n)[^]*?(\\n/\\* end of totem:${name} \\*/)`)
  if (!re.test(html)) throw new Error(`index.html has no totem:${name} marks`)
  html = html.replace(re, (_, a, z) => a + body + z)
}
put('css', text(css)); put('js', script)
// and their licences, which go with every copy
const lib = (f) => readFileSync(here('node_modules/' + f), 'utf8').trim().replace(/[&<>]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' })[c])
const licences = [['TOTEMui', '@totemui/svelte/LICENSE'], ['Svelte', 'svelte/LICENSE.md'], ['Departure Mono', '@totemui/svelte/dist/fonts/DepartureMono-OFL.txt']]
  .map(([name, f]) => `== ${name} ==\n\n${lib(f)}`).join('\n\n\n')
const marks = /(<!-- totem:licences[^\n]*-->\n)[^]*?(\n<!-- end of totem:licences -->)/
if (!marks.test(html)) throw new Error('index.html has no totem:licences marks')
html = html.replace(marks, (_, a, z) => a + licences + z)
if (process.argv.includes('--check')) {
  if (html !== readFileSync(page, 'utf8')) { console.error('tools/editor/index.html does not have the current components: npm run build'); process.exit(1) }
  console.log('ok')
} else {
  writeFileSync(page, html)
  if (process.argv.includes('--sizes')) console.log(Object.entries(Object.values(js.metafile.outputs)[0].inputs).map(([f, x]) => [x.bytesInOutput, f]).sort((a, b) => b[0] - a[0]).slice(0, 25).join('\n'))
  console.log(`js ${(script.length / 1024).toFixed(0)} KiB, css ${(text(css).length / 1024).toFixed(0)} KiB`)
}
