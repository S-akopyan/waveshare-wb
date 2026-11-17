import { test, expect } from '@playwright/test'
const snapshot = {
  selectedId: 'app:0000000000000001', channels: ['Системный звук', 'Discord', 'Google Chrome', 'Baldur’s Gate 3', 'Telegram'].map((name, i) => ({ id: i === 0 ? 'master' : `app:${String(i).padStart(16, '0')}`, name, volume: i ? 42 : 80, muted: false, available: true, iconUrl: `data:image/svg+xml,${encodeURIComponent(`<svg xmlns="http://www.w3.org/2000/svg" width="320" height="320"><rect width="320" height="320" rx="80" fill="${['#17233d', '#5865f2', '#ea4335', '#9b713f', '#229ed9'][i]}"/><text x="160" y="205" font-size="150" font-family="sans-serif" fill="white" text-anchor="middle">${name[0]}</text></svg>`)}` })),
  connection: { connected: true, mode: 'wifi', host: '192.168.1.195', port: 'COM3', ports: ['COM3'], paired: true, firmware: 'MediaKnob-0.7.1', brightness: 78, status: 'Контроллер готов' }, media: { title: 'Midnight City', artist: 'M83', playback: 'Playing', position: 47, duration: 244 }, busy: false, notice: 'Команда выполнена'
}
test.beforeEach(async ({ page }) => {
  await page.addInitScript(state => {
    const listeners: ((event: { data: unknown }) => void)[] = [];
    Object.assign(window, { commands: [], rejectProfileSave: false, pushNative: (data: unknown) => listeners.forEach(cb => cb({ data })), chrome: { webview: {
      addEventListener: (_: string, cb: typeof listeners[number]) => listeners.push(cb),
      removeEventListener: (_: string, cb: typeof listeners[number]) => { const i = listeners.indexOf(cb); if (i >= 0) listeners.splice(i, 1) },
      postMessage: (command: { action: string; requestId: string }) => { (window as unknown as { commands: unknown[] }).commands.push(command); if (command.action === 'profileSave') setTimeout(() => listeners.forEach(cb => cb({ data: { type: 'result', requestId: command.requestId, ok: !(window as unknown as { rejectProfileSave: boolean }).rejectProfileSave, error: 'Профиль не принят устройством' } })), 10); if (command.action === 'ready') setTimeout(() => listeners.forEach(cb => cb({ data: { type: 'state', payload: state } })), 0) }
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
  await page.locator('.knob-screen-content').evaluate(async el => { await Promise.all(el.getAnimations().map(animation => animation.finished)) })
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

test('knob preview shows compact master metadata and preserves application art and ring', async ({ page }) => {
  const preview = page.locator('.knob-preview')
  await expect(preview.locator('.knob-track-title')).toHaveCount(0)
  expect((await preview.locator('.knob-source-icon').boundingBox())!.width).toBeCloseTo(154, 1)
  const ring = await preview.locator('.ring-value').getAttribute('d')
  await page.evaluate(state => { state.selectedId = 'master'; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  await expect(preview.locator('.knob-track-title')).toHaveText('Midnight City')
  await expect(preview.locator('.knob-track-artist')).toHaveText('M83')
  expect((await preview.locator('.knob-source-icon').boundingBox())!.width).toBeCloseTo(102.667, 1)
  expect(await preview.locator('.ring-value').getAttribute('d')).toBe(ring)
  await expect(preview.locator('button')).toHaveCount(0)
  expect(await preview.innerText()).not.toContain('%')
  await page.evaluate(state => { state.selectedId = 'master'; state.media.title = 'Очень длинное название '.repeat(20); state.media.artist = 'Исполнитель '.repeat(20); (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  for (const selector of ['.knob-track-title', '.knob-track-artist']) {
    expect(await preview.locator(selector).evaluate(el => { const css = getComputedStyle(el); return el.scrollWidth > el.clientWidth && css.textOverflow === 'ellipsis' && css.whiteSpace === 'nowrap' && css.overflow === 'hidden' })).toBe(true)
  }
  await page.evaluate(state => { state.selectedId = 'master'; state.media.playback = 'Closed'; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  await expect(preview.locator('.knob-track-title')).toHaveText('Ничего не играет')
  await expect(preview.locator('.knob-track-artist')).toHaveText('')
  await page.evaluate(state => { state.selectedId = 'master'; state.media.title = ''; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  await expect(preview.locator('.knob-track-title')).toHaveText('Без названия')
})

test('knob source transition is bounded and respects reduced motion', async ({ page }) => {
  const content = page.locator('.knob-screen-content')
  await page.evaluate(state => { state.selectedId = 'master'; (window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state }) }, snapshot)
  await expect(content).toHaveCSS('animation-duration', '0.28s')
  await expect(content).toHaveCSS('animation-iteration-count', '1')
  await expect(content.locator('.knob-volume-ring')).toHaveCount(1)
  expect(await content.evaluate(el => el.getAnimations().map(animation => (animation.effect as KeyframeEffect).target === el))).toEqual([true])
  await expect(page.locator('.knob-preview')).toHaveCSS('overflow', 'hidden')
  await page.emulateMedia({ reducedMotion: 'reduce' })
  await expect(content).toHaveCSS('animation-name', 'none')
})

test('opaque square art stays inside the safe circle and below the volume ring throughout source motion', async ({ page }) => {
  await page.evaluate(state => {
    state.selectedId = state.channels[1].id
    state.channels[1].volume = 100
    state.channels[1].iconUrl = `data:image/svg+xml,${encodeURIComponent('<svg xmlns="http://www.w3.org/2000/svg" width="1024" height="1024"><rect width="1024" height="1024" fill="red"/></svg>')}`
    ;(window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state })
  }, snapshot)
  const result = await page.locator('.knob-screen-content').evaluate(el => {
    const art = el.querySelector<HTMLElement>('.knob-source-icon')!
    const ring = el.querySelector<SVGPathElement>('.ring-value')!
    art.style.pointerEvents = 'auto'
    ring.style.pointerEvents = 'stroke'
    const animation = el.getAnimations()[0]
    animation.pause()
    return [0, 70, 140, 210, 280].map(time => {
      animation.currentTime = time
      const box = el.getBoundingClientRect()
      const hit = (x: number, y: number) => document.elementFromPoint(box.x + x / 240 * box.width, box.y + y / 240 * box.height)
      return { ringOnTop: hit(120, 11) === ring, cornerClipped: hit(40, 40) !== art, centerVisible: hit(120, 120) === art }
    })
  })
  expect(result).toEqual(Array(5).fill({ ringOnTop: true, cornerClipped: true, centerVisible: true }))
})

test('missing application artwork uses a compact monitor glyph inside the same safe circle', async ({ page }) => {
  await page.evaluate(state => {
    state.channels[1].iconUrl = ''
    ;(window as unknown as { pushNative: (data: unknown) => void }).pushNative({ type: 'state', payload: state })
  }, snapshot)
  const fallback = page.locator('.knob-fallback-icon')
  await expect(fallback).toBeVisible()
  expect(await fallback.evaluate(el => {
    const css = getComputedStyle(el)
    return parseFloat(css.paddingLeft) > 0 && el.closest('.knob-art-viewport') !== null
  })).toBe(true)
  await expect(page.locator('.knob-volume-ring')).toHaveCount(1)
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
test('room editor saves a directly bound startup card nested in a group without retaining password', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByLabel('Комната', { exact: true }).fill('Кабинет')
  await page.getByTestId('card-row-lighting').click()
  await page.locator('.widget-add-actions').getByRole('button', { name: 'Освещение', exact: true }).click()
  await page.getByLabel('Название карточки', { exact: true }).fill('Настольная лампа')
  await page.getByLabel('ID устройства', { exact: true }).fill('test-light')
  await page.getByLabel('Параметр устройства', { exact: true }).fill('Brightness')
  await page.getByLabel('Стартовый экран', { exact: true }).selectOption({ label: 'Настольная лампа · Освещение' })
  await page.getByLabel('Адрес брокера', { exact: true }).fill('192.168.1.10')
  await page.getByLabel('Пароль MQTT', { exact: true }).fill('test-only-secret')
  await page.getByRole('button', { name: 'Сохранить и передать', exact: true }).click()
  const command = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { room: string; start: string; cards: { id: string; parent: string; device: string; control: string }[] }; broker: { password: string } }[] }).commands.at(-1)!)
  expect(command.action).toBe('profileSave'); expect(command.profile.room).toBe('Кабинет')
  expect(command.profile.cards.find(c => c.id === command.profile.start)).toMatchObject({ parent: 'lighting', device: 'test-light', control: 'Brightness' })
  expect(command.broker.password).toBe('test-only-secret')
  await expect(page.getByLabel('Пароль MQTT', { exact: true })).toHaveValue('')
  expect(await page.evaluate(() => localStorage.length)).toBe(0)
  await page.screenshot({ path: 'C:/Waveshare/artifacts/widget-editor-preview.png', fullPage: true })
})
test('room editor prevents deleting a nonempty group and excludes cyclic parents', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByTestId('card-row-lighting').click()
  await page.locator('.widget-add-actions').getByRole('button', { name: 'Группа', exact: true }).click()
  await page.getByLabel('Название карточки', { exact: true }).fill('Рабочий свет')
  await page.getByTestId('card-row-lighting').click()
  await expect(page.getByLabel('Расположение', { exact: true }).locator('option')).toHaveCount(2)
  await page.getByRole('button', { name: 'Удалить карточку', exact: true }).click()
  await expect(page.getByRole('alert')).toContainText('Сначала переместите')
})
test('failed profile acknowledgement preserves dirty draft and entered secret', async ({ page }) => {
  await page.evaluate(() => { (window as unknown as { rejectProfileSave: boolean }).rejectProfileSave = true })
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByLabel('Комната', { exact: true }).fill('Несохранённая')
  await page.getByLabel('Пароль MQTT', { exact: true }).fill('test-only-unsaved')
  await page.getByRole('button', { name: 'Сохранить и передать', exact: true }).click()
  await expect(page.getByRole('alert')).toContainText('Профиль не принят')
  await expect(page.getByLabel('Пароль MQTT', { exact: true })).toHaveValue('test-only-unsaved')
  await expect(page.getByText('Есть изменения', { exact: true })).toBeVisible()
  await expect(page.getByRole('button', { name: 'Передать повторно', exact: true })).toBeDisabled()
})

test('page transitions preserve the room draft and respect reduced motion', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByLabel('Комната', { exact: true }).fill('Мой кабинет')
  await page.getByRole('button', { name: 'Микшер', exact: true }).click()
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await expect(page.getByLabel('Комната', { exact: true })).toHaveValue('Мой кабинет')
  expect(await page.locator('.page-transition:not([hidden])').evaluate(element => getComputedStyle(element).animationName)).toBe('page-enter')
  await page.emulateMedia({ reducedMotion: 'reduce' })
  expect(await page.locator('.page-transition:not([hidden])').evaluate(element => getComputedStyle(element).animationName)).toBe('none')
})
