import { test, expect } from '@playwright/test'
const snapshot = {
  selectedId: 'app:0000000000000001', channels: ['Системный звук', 'Discord', 'Google Chrome', 'Baldur’s Gate 3', 'Telegram'].map((name, i) => ({ id: i === 0 ? 'master' : `app:${String(i).padStart(16, '0')}`, name, volume: i ? 42 : 80, muted: false, available: true, iconUrl: `data:image/svg+xml,${encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="320" height="320"><rect width="320" height="320" rx="80" fill="${['#17233d', '#5865f2', '#ea4335', '#9b713f', '#229ed9'][i]}"/><text x="160" y="205" font-size="150" font-family="sans-serif" fill="white" text-anchor="middle">${name[0]}</text></svg>`)}` })),
  connection: { connected: true, mode: 'wifi', host: '192.168.1.195', port: 'COM3', ports: ['COM3'], paired: true, firmware: 'MediaKnob-0.7.1', brightness: 78, status: 'Контроллер готов' }, media: { title: 'Midnight City', artist: 'M83', playback: 'Playing', position: 47, duration: 244 }, busy: false, notice: 'Команда выполнена'
}
test.beforeEach(async ({ page }) => {
  await page.addInitScript(state => {
    const listeners: ((event: { data: unknown }) => void)[] = [];
    Object.assign(window, { commands: [], pushNative: (data: unknown) => listeners.forEach(cb => cb({ data })), chrome: { webview: {
      addEventListener: (_: string, cb: typeof listeners[number]) => listeners.push(cb),
      removeEventListener: (_: string, cb: typeof listeners[number]) => { const i = listeners.indexOf(cb); if (i >= 0) listeners.splice(i, 1) },
      postMessage: (command: { action: string }) => { (window as unknown as { commands: unknown[] }).commands.push(command); if (command.action === 'ready') setTimeout(() => listeners.forEach(cb => cb({ data: { type: 'state', payload: state } })), 0) }
    } } })
  }, snapshot)
  await page.goto('/')
  await expect(page.locator('[data-channel]')).toHaveCount(5)
})
test('selection, mute, keyboard volume and transport reach native bridge', async ({ page }) => {
  const commands = () => page.evaluate(() => (window as unknown as { commands: { action: string; target?: string; volume?: number; text?: string }[] }).commands)
  await page.getByRole('button', { name: 'Выбрать Google Chrome', exact: true }).click()
  expect((await commands()).at(-1)).toMatchObject({ action: 'select', target: 'app:0000000000000002' })
  await page.getByRole('button', { name: 'Звук Discord', exact: true }).click()
  expect((await commands()).at(-1)).toMatchObject({ action: 'mute', target: 'app:0000000000000001' })
  const slider = page.locator('[data-channel="app:0000000000000001"]').getByRole('slider')
  await slider.focus(); await slider.press('ArrowRight')
  expect((await commands()).at(-1)).toMatchObject({ action: 'volume', target: 'app:0000000000000001', volume: 43 })
  await page.getByRole('button', { name: 'Следующий трек', exact: true }).first().click()
  expect((await commands()).at(-1)).toMatchObject({ action: 'transport', text: 'next' })
})
test('settings validate pairing and clear submitted secrets', async ({ page }) => {
  await page.getByTestId('settings-button').click()
  await page.getByRole('tab', { name: 'Wi-Fi', exact: true }).click()
  await page.getByLabel('Название сети', { exact: true }).fill('Home')
  await page.getByLabel('Пароль сети', { exact: true }).fill('short')
  await expect(page.getByRole('button', { name: 'Сохранить сеть и подключить' })).toBeDisabled()
  await page.getByLabel('Пароль сети', { exact: true }).fill('secret1234')
  await page.getByRole('button', { name: 'Сохранить сеть и подключить' }).click()
  await expect(page.getByLabel('Пароль сети', { exact: true })).toHaveValue('')
  await expect(page.getByRole('button', { name: 'Сопрячь устройство' })).toBeDisabled()
  expect(await page.evaluate(() => localStorage.length)).toBe(0)
})
test('layout stays within window and uses local resources', async ({ page }) => {
  const errors: string[] = []; page.on('pageerror', error => errors.push(error.message))
  await page.screenshot({ path: 'C:/Waveshare/artifacts/shadcn-desktop-preview.png', fullPage: true })
  await page.setViewportSize({ width: 940, height: 740 })
  expect(await page.evaluate(() => document.documentElement.scrollWidth <= innerWidth)).toBe(true)
  await page.getByTestId('settings-button').click()
  await expect(page.getByRole('dialog')).toBeVisible()
  expect(errors).toEqual([])
  expect(await page.evaluate(() => performance.getEntriesByType('resource').every(r => r.name.startsWith(location.origin) || r.name.startsWith('data:')))).toBe(true)
})
test('clicking a thumb without moving still accepts later native volume updates', async ({ page }) => {
  const slider = page.locator('[data-channel="app:0000000000000001"]').getByRole('slider')
  await slider.click()
  await page.evaluate(state => { state.channels[1].volume = 71; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  await expect(slider).toHaveAttribute('aria-valuenow', '71')
})
test('brightness settings send a bounded command and clock arc spans the upper 280 degrees', async ({ page }) => {
  const geometry = await page.locator('.ring-value').evaluate(path => {
    const arc = path as SVGPathElement, length = arc.getTotalLength()
    return [arc.getPointAtLength(0), arc.getPointAtLength(length / 2), arc.getPointAtLength(length)].map(p => ({ x: p.x, y: p.y }))
  })
  expect(geometry[0].x).toBeCloseTo(49.936, 0); expect(geometry[0].y).toBeCloseTo(203.499, 0)
  expect(geometry[1].x).toBeCloseTo(120, 0); expect(geometry[1].y).toBeLessThan(12)
  expect(geometry[2].x).toBeCloseTo(190.064, 0); expect(geometry[2].y).toBeCloseTo(203.499, 0)
  await page.getByTestId('settings-button').click()
  const slider = page.getByRole('slider', { name: 'Яркость экрана' })
  await expect(slider).toHaveAttribute('aria-valuemin', '1')
  await slider.focus(); await slider.press('ArrowLeft')
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'brightness', volume: 77 })
})
test('device preview keeps its main screen free of transport icons', async ({ page }) => {
  await expect(page.locator('.knob-preview button')).toHaveCount(0)
  await expect(page.getByRole('button', { name: 'Пуск / пауза', exact: true })).toHaveCount(1)
  await expect(page.getByText('Касание — Play/Pause. Свайп вверх — меню.')).toBeVisible()
})
test('brightness drag retains submitted level until device echo arrives', async ({ page }) => {
  await page.getByTestId('settings-button').click()
  const slider = page.getByRole('slider', { name: 'Яркость экрана' })
  const box = (await slider.boundingBox())!
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2)
  await page.mouse.down(); await page.mouse.move(box.x - 70, box.y + box.height / 2, { steps: 8 }); await page.mouse.up()
  const target = await page.evaluate(() => (window as unknown as { commands: { action: string; volume: number }[] }).commands.filter(c => c.action === 'brightness').at(-1)!.volume)
  expect(target).not.toBe(78)
  await expect(slider).toHaveAttribute('aria-valuenow', String(target))
  await page.evaluate(state => (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }), snapshot)
  await expect(slider).toHaveAttribute('aria-valuenow', String(target))
  await page.evaluate(({ state, target }) => { state.connection.brightness = target; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, { state: snapshot, target })
  await expect(slider).toHaveAttribute('aria-valuenow', String(target))
})


