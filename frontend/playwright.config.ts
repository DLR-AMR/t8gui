import { defineConfig } from '@playwright/test';

// End-to-end test against the real server. T8GUI_SERVER points to the t8gui executable (set by ctest).
const server = process.env.T8GUI_SERVER ?? '../build/src/server/t8gui';
const port = Number(process.env.T8GUI_E2E_PORT ?? 18230);

export default defineConfig({
  testDir: './e2e',
  timeout: 120_000,
  reporter: 'list',
  use: {
    baseURL: `http://127.0.0.1:${port}`,
    viewport: { width: 1440, height: 900 },
    launchOptions: { args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] },
    screenshot: 'only-on-failure',
  },
  webServer: {
    command: `${server} --port ${port} --strict-port --token e2e --data-dir ../test/data --max-np 4`,
    // Ready when the banner is printed. (Probing the port instead hangs on some WSL setups.)
    wait: { stdout: /Open in your browser/ },
    reuseExistingServer: false,
    timeout: 60_000,
  },
});
