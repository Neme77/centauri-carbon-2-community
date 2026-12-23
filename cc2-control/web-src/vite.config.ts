import { fileURLToPath } from 'node:url'
import { readdirSync, readFileSync, writeFileSync } from 'node:fs'
import { defineConfig, type UserConfig, type Plugin } from 'vite'
import preact from '@preact/preset-vite'
import tailwindcss from '@tailwindcss/vite'
import { viteSingleFile } from 'vite-plugin-singlefile'

// Keep English text intact in the offline page. Store each recurring word
// of the snake_case keys once and reconstruct the keys when loading.
const bundledEnglish = (): Plugin => ({
  name: 'cc2-bundled-english',
  apply: 'build',
  enforce: 'pre',
  resolveId(id) {
    if (id === '../../public/locales/en.json') return '\0cc2-english'
  },
  load(id) {
    if (id !== '\0cc2-english') return
    const file = fileURLToPath(new URL('./public/locales/en.json', import.meta.url))
    this.addWatchFile(file)
    const source: Record<string, string> = JSON.parse(readFileSync(file, 'utf8'))
    const groups: Record<string, Record<string, string>> = Object.create(null)
    const words = new Map<string, number>()
    for (const key of Object.keys(source)) {
      for (const word of key.slice(key.indexOf('.') + 1).split('_')) {
        if (!words.has(word)) words.set(word, words.size)
      }
    }
    const width = (words.size - 1).toString(36).length
    for (const [key, value] of Object.entries(source)) {
      const split = key.indexOf('.') + 1
      const prefix = key.slice(0, split)
      groups[prefix] ??= Object.create(null)
      const encoded = key
        .slice(split)
        .split('_')
        .map(word => Number(words.get(word)).toString(36).padStart(width, '0'))
        .join('')
      groups[prefix][`k${encoded}`] = value
    }
    return `const en = Object.create(null)
      const words = ${JSON.stringify([...words.keys()])}
      for (const [prefix, group] of Object.entries(${JSON.stringify(groups)})) {
        for (const [code, text] of Object.entries(group)) {
          const suffix = []
          for (let i = 1; i < code.length; i += ${width}) suffix.push(words[parseInt(code.slice(i, i + ${width}), 36)])
          en[prefix + suffix.join('_')] = text
        }
      }
      export default en`
  },
})

/* The localisation files are served whole to a memory-constrained device, so
 * the shipped copy is compact JSON. The source files stay readable and remain
 * the single source of truth; test_web_sync_static.py compares the parsed
 * content, not the formatting. */
const compactLocales = (): Plugin => ({
  name: 'cc2-compact-locales',
  closeBundle() {
    const source = fileURLToPath(new URL('./public/locales', import.meta.url))
    const target = fileURLToPath(new URL('../web/locales', import.meta.url))
    for (const name of readdirSync(source).filter(name => name.endsWith('.json'))) {
      const value = JSON.parse(readFileSync(`${source}/${name}`, 'utf8'))
      writeFileSync(`${target}/${name}`, JSON.stringify(value))
    }
  },
})

// `npm run build` writes the single self-contained ../web/index.html and copies public/ (the locales) next to it in ../web/locales.
// `npm run dev` proxies the API to a running CC2 Control: CC2_BACKEND=http://host:8081 npm run dev
const backend = process.env.CC2_BACKEND || 'http://localhost:8081'

export default defineConfig(async ({ mode, command }): Promise<UserConfig> => {
  if (mode === 'demo' && command !== 'serve')
    throw new Error('Demo is development-only; use npm run build for firmware')
  const demo = mode === 'demo'
  const preview = demo ? (await import('./preview/plugin.ts')).previewPlugin() : null
  return {
    plugins: [
      ...(preview ? [preview] : []),
      bundledEnglish(),
      preact(),
      tailwindcss(),
      viteSingleFile(),
      compactLocales(),
    ],
    resolve: { alias: { '@': fileURLToPath(new URL('./src', import.meta.url)) } },
    server: demo ? { host: '127.0.0.1' } : { proxy: { '/api': backend, '/i18n': backend } },
    build: { outDir: '../web', emptyOutDir: false, target: 'esnext', modulePreload: false, cssMinify: 'lightningcss' },
  }
})
