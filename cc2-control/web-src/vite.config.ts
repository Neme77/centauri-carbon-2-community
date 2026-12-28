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
        words.set(word, (words.get(word) ?? 0) + 1)
      }
    }
    // One character for frequent words. The remaining prefixes take a second character.
    const alphabet = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_$'
    const dictionary = [...words.keys()].sort((a, b) => Number(words.get(b)) - Number(words.get(a)))
    const cutoff = 44
    if (dictionary.length > cutoff + (64 - cutoff) * 64 || dictionary.some(word => word.includes('|')))
      throw new Error('Review English key dictionary')
    const codes = new Map(
      dictionary.map((word, i) => {
        const n = i - cutoff
        return [word, n < 0 ? alphabet[i] : alphabet[cutoff + Math.floor(n / 64)] + alphabet[n % 64]]
      })
    )
    for (const [key, value] of Object.entries(source)) {
      const split = key.indexOf('.') + 1
      const prefix = key.slice(0, split)
      groups[prefix] ??= Object.create(null)
      const encoded = key
        .slice(split)
        .split('_')
        .map(word => codes.get(word))
        .join('')
      if (!encoded || encoded in groups[prefix]) throw new Error('Invalid English key')
      groups[prefix][encoded] = value
    }
    // Store suffixes together to avoid a field prefix and object-key quoting for every label.
    // Keep an entry only if it saves more than its own dictionary bytes.
    const frequency = new Map<string, number>()
    for (const text of Object.values(source)) {
      for (const word of text.match(/[A-Za-z]{5,}/g) ?? []) frequency.set(word, (frequency.get(word) ?? 0) + 1)
    }
    const labels = [...frequency.keys()]
      .filter(word => (word.length - 3) * (frequency.get(word) ?? 0) > word.length + 1)
      .slice(0, 4096)
    const lookup = new Map(labels.map((word, i) => [word, `~${alphabet[i >> 6]}${alphabet[i & 63]}`]))
    const pack = (text: string) =>
      text.replace(/~|[A-Za-z]{5,}/g, word => (word === '~' ? '~~' : (lookup.get(word) ?? word)))
    const packed = Object.entries(groups).map(([prefix, group]) => [
      prefix,
      Object.keys(group).join('|'),
      Object.values(group).map(pack),
    ])
    return `const en = Object.create(null)
      const alphabet = ${JSON.stringify(alphabet)}
      const words = ${JSON.stringify(dictionary.join('|'))}.split('|')
      const labels = ${JSON.stringify(labels.join('|'))}.split('|')
      const unpack = text => text.replace(/~~|~[0-9A-Za-z_$]{2}/g, token =>
        token === '~~' ? '~' : labels[alphabet.indexOf(token[1])*64 + alphabet.indexOf(token[2])])
      for (const [prefix, codes, values] of ${JSON.stringify(packed)}) {
        let offset = 0
        for (const code of codes.split('|')) {
          const suffix = []
          for (let i = 0; i < code.length;) {
            const p = alphabet.indexOf(code[i++])
            suffix.push(words[p < ${cutoff} ? p : ${cutoff} + (p - ${cutoff}) * 64 + alphabet.indexOf(code[i++])])
          }
          en[prefix + suffix.join('_')] = unpack(values[offset++])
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
