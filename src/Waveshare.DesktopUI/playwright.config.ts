import { defineConfig } from '@playwright/test'
export default defineConfig({ testDir: './tests', use: { baseURL: 'http://127.0.0.1:4173', browserName: 'chromium', channel: 'chrome', viewport: { width: 1200, height: 820 } }, webServer: { command: 'node node_modules/vite/bin/vite.js preview --host 127.0.0.1 --port 4173', url: 'http://127.0.0.1:4173', reuseExistingServer: false }, workers: 1 })
