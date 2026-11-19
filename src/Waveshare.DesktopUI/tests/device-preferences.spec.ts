import { test, expect, type Page } from '@playwright/test'

const snapshot = {
  selectedId: 'master', channels: [], connection: { connected: true, mode: 'wifi', host: '192.0.2.1', port: '', ports: [], paired: true, firmware: 'test', brightness: 78, status: 'Готово', sleepSeconds: 30, hapticsEnabled: true, hapticsAvailable: true, displaySleeping: false },
  media: { title: '', artist: '', playback: 'Closed', position: 0, duration: 0 }, busy: false, notice: ''
}
async function push(page: Page, fields: Record<string, unknown>) {
  await page.evaluate(({ state, fields }) => {
    Object.assign(state.connection, fields)
    ;(window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state })
  }, { state: snapshot, fields })
}
test.beforeEach(async ({ page }) => {
  await page.addInitScript(state => {
    const listeners: ((event: { data: unknown }) => void)[] = []
    Object.assign(window, { commands: [], rejectPreferences: false, pushNative: (data: unknown) => [...listeners].forEach(cb => cb({ data })), chrome: { webview: {
      addEventListener: (_: string, cb: typeof listeners[number]) => listeners.push(cb),
      removeEventListener: (_: string, cb: typeof listeners[number]) => { const i = listeners.indexOf(cb); if (i >= 0) listeners.splice(i, 1) },
      postMessage: (command: { action: string; requestId: string }) => {
        ;(window as unknown as { commands: unknown[] }).commands.push(command)
        if (command.action === 'ready') setTimeout(() => [...listeners].forEach(cb => cb({ data: { type: 'state', payload: state } })), 0)
        else setTimeout(() => [...listeners].forEach(cb => cb({ data: { type: 'result', requestId: command.requestId, ok: !(window as unknown as { rejectPreferences: boolean }).rejectPreferences, error: 'Устройство недоступно' } })), 0)
      }
    } } })
  }, snapshot)
  await page.goto('/')
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Устройство', exact: true }).click()
})

test('settings retain dirty and pending edits until an actual matching device echo', async ({ page }) => {
  const sleep = page.getByLabel('Выключать экран через', { exact: true })
  await expect(sleep).toHaveValue('30')
  await sleep.selectOption('60')
  await page.getByRole('switch', { name: 'Вибрация' }).click()
  await push(page, { sleepSeconds: 30, hapticsEnabled: true })
  await expect(sleep).toHaveValue('60')
  await expect(page.getByRole('switch', { name: 'Вибрация' })).not.toBeChecked()
  await page.getByRole('button', { name: 'Сохранить настройки', exact: true }).click()
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'deviceSettings', sleepSeconds: 60, hapticsEnabled: false })
  await push(page, { sleepSeconds: 30, hapticsEnabled: true })
  await expect(sleep).toHaveValue('60')
  await expect(page.getByText('Ожидаем подтверждения…')).toBeVisible()
  await push(page, { sleepSeconds: 60, hapticsEnabled: false })
  await expect(page.getByText('Настройки сохранены.')).toBeVisible()
  await expect(page.getByRole('button', { name: 'Сохранить настройки', exact: true })).toBeDisabled()
})

test('unconfirmed settings time out visibly while keeping the draft for retry', async ({ page }) => {
  await page.clock.install()
  await page.getByLabel('Выключать экран через', { exact: true }).selectOption('120')
  await page.getByRole('button', { name: 'Сохранить настройки', exact: true }).click()
  await page.clock.runFor(50)
  await page.clock.fastForward(5100)
  await expect(page.getByRole('alert')).toContainText('Устройство не подтвердило настройки')
  await expect(page.getByLabel('Выключать экран через', { exact: true })).toHaveValue('120')
  await expect(page.getByRole('button', { name: 'Сохранить настройки', exact: true })).toBeEnabled()
})

test('wake and haptic test send native commands, with no local sleeping echo', async ({ page }) => {
  await push(page, { displaySleeping: true })
  await page.getByRole('button', { name: 'Разбудить экран', exact: true }).click()
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'wake' })
  await expect(page.getByText('Экран спит')).toBeVisible()
  await page.getByRole('button', { name: 'Проверить вибрацию', exact: true }).click()
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'hapticTest' })
  await push(page, { displaySleeping: false })
  await expect(page.getByRole('button', { name: 'Разбудить экран', exact: true })).toHaveCount(0)
})

test('legacy and disconnected devices cannot send preferences or vibration tests', async ({ page }) => {
  await push(page, { sleepSeconds: null, hapticsEnabled: null, hapticsAvailable: null, displaySleeping: null })
  await expect(page.getByLabel('Выключать экран через', { exact: true })).toBeDisabled()
  await expect(page.getByRole('switch', { name: 'Вибрация' })).toBeDisabled()
  await expect(page.getByRole('button', { name: 'Проверить вибрацию', exact: true })).toBeDisabled()
  await push(page, { connected: false })
  await expect(page.getByRole('button', { name: 'Сохранить настройки', exact: true })).toBeDisabled()
})

test('bridge rejection is visible and leaves unsaved settings available', async ({ page }) => {
  await page.evaluate(() => { (window as unknown as { rejectPreferences: boolean }).rejectPreferences = true })
  await page.getByLabel('Выключать экран через', { exact: true }).selectOption('0')
  await page.getByRole('button', { name: 'Сохранить настройки', exact: true }).click()
  await expect(page.getByRole('alert')).toContainText('Устройство недоступно')
  await expect(page.getByLabel('Выключать экран через', { exact: true })).toHaveValue('0')
})

test('missing vibration hardware disables its controls while allowing sleep settings', async ({ page }) => {
  await push(page, { hapticsAvailable: false, hapticsEnabled: false })
  await expect(page.getByRole('switch', { name: 'Вибрация' })).toBeDisabled()
  await expect(page.getByRole('button', { name: 'Проверить вибрацию', exact: true })).toBeDisabled()
  await page.getByLabel('Выключать экран через', { exact: true }).selectOption('15')
  await expect(page.getByRole('button', { name: 'Сохранить настройки', exact: true })).toBeEnabled()
})

test('sleep changes preserve an enabled preference when the motor is unavailable', async ({ page }) => {
  await push(page, { hapticsAvailable: false, hapticsEnabled: true })
  await expect(page.getByRole('switch', { name: 'Вибрация' })).toBeDisabled()
  await expect(page.getByRole('switch', { name: 'Вибрация' })).toBeChecked()
  await page.getByLabel('Выключать экран через', { exact: true }).selectOption('300')
  await page.getByRole('button', { name: 'Сохранить настройки', exact: true }).click()
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'deviceSettings', sleepSeconds: 300, hapticsEnabled: true })
})

test('vibration test waits for an enabled device echo and preserves other draft edits', async ({ page }) => {
  await push(page, { hapticsEnabled: false })
  await expect(page.getByRole('button', { name: 'Проверить вибрацию', exact: true })).toBeDisabled()
  await page.getByLabel('Выключать экран через', { exact: true }).selectOption('120')
  await page.getByRole('switch', { name: 'Вибрация' }).click()
  await expect(page.getByRole('button', { name: 'Проверить вибрацию', exact: true })).toBeDisabled()
  await push(page, { hapticsEnabled: false, sleepSeconds: 30 })
  await expect(page.getByLabel('Выключать экран через', { exact: true })).toHaveValue('120')
  await page.getByRole('button', { name: 'Сохранить настройки', exact: true }).click()
  await push(page, { hapticsEnabled: true, sleepSeconds: 120 })
  await expect(page.getByRole('button', { name: 'Проверить вибрацию', exact: true })).toBeEnabled()
})
