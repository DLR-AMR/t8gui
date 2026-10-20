import { existsSync, readFileSync, readdirSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { defineConfig } from 'vitest/config';
import { svelte } from '@sveltejs/vite-plugin-svelte';

// During development the C++ server runs separately (default http://127.0.0.1:8080). Start it with
// --token <t> and export T8GUI_TOKEN=<t> before `npm run dev` so the proxy can authenticate.
const target = process.env.T8GUI_SERVER ?? 'http://127.0.0.1:8080';
const token = process.env.T8GUI_TOKEN ?? '';

const packageJson = JSON.parse(readFileSync(new URL('./package.json', import.meta.url), 'utf8'));
// Svelte is compiled away, but its small runtime is part of the bundle.
const { svelte: svelteVersion, ...buildTools } = packageJson.devDependencies;
const runtimePackages = { ...packageJson.dependencies, svelte: svelteVersion };

/** The license text of an installed package: its LICENSE file, or the license named in its package.json. */
function packageLicense(directory: string, fallback: string): string {
  const file = readdirSync(directory).find((name) => /^(licen[cs]e|copying)/i.test(name));
  return file ? readFileSync(`${directory}/${file}`, 'utf8').trim() : fallback;
}

/**
 * Writes licenses.txt next to the page: the license texts of the C++ libraries linked into t8gui (listed by CMake in
 * the file T8GUI_LICENSE_LIST, one name=path per line) and of the npm packages that run in the browser, which are
 * the dependencies of package.json, svelte and everything they need. Licenses ask for their text to travel with the
 * code, and the bundler removes the comments that carry it.
 */
function licenses() {
  const root = fileURLToPath(new URL('.', import.meta.url));
  return {
    name: 't8gui-licenses',
    generateBundle() {
      const entries: { name: string; version: string; license: string; text: string }[] = [];
      const list = process.env.T8GUI_LICENSE_LIST;
      for (const item of list && existsSync(list) ? readFileSync(list, 'utf8').split('\n').filter(Boolean) : []) {
        const [name, path] = [item.slice(0, item.indexOf('=')), item.slice(item.indexOf('=') + 1)];
        if (existsSync(path)) entries.push({ name, version: '', license: '', text: readFileSync(path, 'utf8').trim() });
      }
      const seen = new Set<string>();
      const visit = (name: string) => {
        if (seen.has(name)) return;
        seen.add(name);
        const directory = `${root}node_modules/${name}`;
        const info = JSON.parse(readFileSync(`${directory}/package.json`, 'utf8'));
        entries.push({ name, version: info.version, license: info.license, text: packageLicense(directory, info.license) });
        Object.keys(info.dependencies ?? {}).forEach(visit);
      };
      Object.keys(runtimePackages).forEach(visit);
      // Equal texts, such as the MIT license of many packages, are printed once for all of them.
      const groups = new Map<string, string[]>();
      for (const entry of entries) {
        const label = `${entry.name}${entry.version ? ` ${entry.version}` : ''}`;
        groups.set(entry.text, [...(groups.get(entry.text) ?? []), label]);
      }
      const bar = '='.repeat(78);
      const text = [...groups].map(([license, names]) => `${bar}\n${names.join('\n')}\n${bar}\n\n${license}\n`);
      this.emitFile({ type: 'asset', fileName: 'licenses.txt', source: `Licenses of the third-party software in t8gui.\n\n${text.join('\n')}` });
    },
  };
}

export default defineConfig({
  define: {
    // The versions shown in the About dialog (lib/credits.ts).
    __NPM_PACKAGES__: JSON.stringify({ runtime: runtimePackages, build: buildTools }),
  },
  plugins: [svelte(), licenses()],
  build: {
    target: 'es2022',
    // Vite 6 minifies CSS with esbuild by default, which drops vendor prefixes that Safari needs (-webkit-user-select).
    cssMinify: 'lightningcss',
    chunkSizeWarningLimit: 1500,
  },
  worker: {
    format: 'es',
  },
  server: {
    proxy: {
      '/api': {
        target,
        changeOrigin: true,
        configure: (proxy) => {
          proxy.on('proxyReq', (request) => {
            request.setHeader('origin', target);
            if (token) request.setHeader('authorization', `Bearer ${token}`);
          });
        },
      },
    },
  },
  test: {
    environment: 'node',
    include: ['src/**/*.test.ts'],
  },
});
