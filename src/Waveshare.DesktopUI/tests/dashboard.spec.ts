import { test, expect } from '@playwright/test'
import type { WidgetCard } from '../src/widgets'
import type { AliceAccount } from '../src/bridge'

test('overview text size is included in the saved knob profile', async ({ page }) => {
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Устройство', exact: true }).click()
  const textSize = page.getByRole('combobox', { name: 'Размер подписей на панели' })
  await expect(textSize).toHaveText('Обычный')
  await textSize.click()
  await page.getByRole('option', { name: 'Крупный', exact: true }).click()
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const profile = await page.evaluate(() => {
    const native = window as unknown as { commands: { action: string; profile?: { overviewTextSize?: number } }[] }
    return native.commands.findLast(command => command.action === 'profileSave')?.profile
  })
  expect(profile?.overviewTextSize).toBe(22)
})

test('Alice account login, catalog and mixed profile survive disconnection', async ({ page }) => {
  const clientId = '1234567890abcdef1234567890abcdef'
  const account: AliceAccount = { connected: true, clientId, devices: [{ id: 'lamp-id', name: 'Лампа', room: 'Кабинет', toggle: true,
    ranges: [{ instance: 'brightness', min: 1, max: 100, step: 1, unit: '%' }] }], scenarios: [{ id: 'evening', name: 'Вечер' }] }
  const update = async (alice: AliceAccount) => page.evaluate(payload => {
    (window as unknown as { pushNative: (message: unknown) => void }).pushNative({ type: 'state', payload })
  }, { ...snapshot, alice })
  const result = async (ok: boolean) => page.evaluate(ok => {
    const native = window as unknown as { commands: { requestId: string }[]; pushNative: (message: unknown) => void }
    native.pushNative({ type: 'result', ok, requestId: native.commands.at(-1)!.requestId, error: 'Вход отменён' })
  }, ok)
  const select = async (label: string, name: string) => {
    await page.getByRole('combobox', { name: label, exact: true }).click()
    await page.getByRole('option', { name, exact: true }).click()
  }
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Дом с Алисой', exact: true }).click()
  const login = page.getByRole('button', { name: 'Войти через Яндекс' })
  await expect(login).toBeDisabled()
  await page.getByLabel('Client ID приложения Яндекса').fill(clientId)
  await login.click()
  expect(await page.evaluate(() => (window as unknown as {commands: object[]}).commands.at(-1))).toMatchObject({ action: 'aliceConnect', clientId })
  await result(false)
  await expect(page.locator('#alice-account [role=alert]')).toHaveText('Вход отменён')
  await login.click()
  await result(true)
  await update(account)
  await expect(page.getByRole('heading', { name: 'Кабинет' })).toBeVisible()
  await expect(page.getByRole('button', { name: 'Добавить в черновик' })).toBeEnabled()
  await page.getByRole('button', { name: 'Обновить', exact: true }).click()
  expect(await page.evaluate(() => (window as unknown as {commands: object[]}).commands.at(-1))).toMatchObject({ action: 'aliceCatalog' })
  await result(true)
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('button', { name: 'Карточка', exact: true }).click()
  await page.getByLabel('Переименовать карточку').fill('Карточка MQTT')
  await page.getByLabel('Переименовать карточку').press('Enter')
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByLabel('Топик команды поворота').fill('test/lamp/set')
  await page.getByTestId('card-row-media').click()
  await page.getByRole('tab', { name: 'Значок и цвет' }).click()
  await page.getByLabel('Свой цвет').fill('#abcdef')
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await select('Источник', 'Дом с Алисой')
  await select('Устройство в Доме с Алисой', 'Кабинет · Лампа')
  const toggle = page.getByRole('switch', { name: 'Включать и выключать устройство' })
  await expect(toggle).toBeChecked()
  await toggle.click()
  await expect(toggle).not.toBeChecked()
  await select('Параметр устройства', 'Без действия')
  await select('Параметр устройства', 'Яркость')
  await select('Сценарий Яндекса', 'Вечер')
  await toggle.click()
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const cards = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
    .commands.findLast(c => c.action === 'profileSave')!.profile.cards)
  const alice = cards.find(card => card.id === 'media')!
  expect(alice).toMatchObject({ kind: 'light', color: '#ABCDEF', min: 1, max: 100, unit: '%', step: 1, device: '', control: '',
    alice: { deviceId: 'lamp-id', toggle: true, range: 'brightness', holdScenario: 'evening' } })
  expect(alice.mqtt).toBeUndefined()
  expect(cards.find(card => card.name === 'Карточка MQTT')?.mqtt?.rangeCommand).toBe('test/lamp/set')
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Дом с Алисой', exact: true }).click()
  await page.getByRole('button', { name: 'Отключить аккаунт' }).click()
  expect(await page.evaluate(() => (window as unknown as {commands: object[]}).commands.at(-1))).toMatchObject({ action: 'aliceDisconnect' })
  await result(true)
  await update({ connected: false, clientId, devices: [], scenarios: [] })
  await expect(login).toBeEnabled()
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await expect(page.getByLabel('Устройство в Доме с Алисой')).toHaveText('Сохранено · lamp-id')
  await select('Источник', 'Устройство MQTT')
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const reverted = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
    .commands.findLast(c => c.action === 'profileSave')!.profile.cards.find(c => c.id === 'media'))
  expect(reverted?.alice).toBeUndefined()
})
test('Alice groups devices by home and imports selected rooms into existing groups', async ({ page }) => {
  const alice: AliceAccount = {
    connected: true, clientId: '', scenarios: [],
    households: [{ id: 'home', name: 'Квартира' }, { id: 'country', name: 'Дача' }],
    rooms: [{ id: 'office', name: 'Кабинет', householdId: 'home' }, { id: 'studio', name: 'Кабинет', householdId: 'country' }],
    devices: [{
      id: 'office-light', name: 'Лампа', room: 'Кабинет', roomId: 'office', type: 'devices.types.light.lamp', toggle: true,
      ranges: [{ instance: 'brightness', min: 1, max: 100, step: 1, unit: '%' }],
    }, { id: 'studio-light', name: 'Торшер', room: 'Кабинет', roomId: 'studio', householdId: 'country', toggle: true, ranges: [] },
    { id: 'vacuum', name: 'Пылесос', room: '', householdId: 'country', toggle: true, ranges: [] }],
  }
  await page.evaluate(payload => (window as unknown as { pushNative: (message: unknown) => void }).pushNative({ type: 'state', payload }), { ...snapshot, alice })
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Дом с Алисой', exact: true }).click()
  const home = page.getByRole('region', { name: 'Квартира' })
  const country = page.getByRole('region', { name: 'Дача' })
  await expect(home.getByText('Лампа', { exact: true })).toBeVisible()
  await expect(country.getByText('Торшер', { exact: true })).toBeVisible()
  await expect(country.getByRole('heading', { name: 'Без комнаты' })).toBeVisible()
  await expect(country.getByText('Пылесос', { exact: true })).toBeVisible()
  await expect(page.getByRole('button', { name: 'Сохранить и передать' })).toHaveCount(0)
  const destination = home.getByRole('combobox', { name: 'Группа на панели' })
  await expect(destination).toHaveText('Создать группу')
  await destination.click()
  const existing = page.getByRole('option', { name: 'Освещение', exact: true })
  await expect(existing).toBeVisible()
  await expect(existing).toHaveCSS('color', 'rgb(250, 250, 250)')
  await existing.click()
  await expect(destination).toHaveText('Освещение')
  for (const select of await country.getByRole('combobox').all()) {
    await select.click()
    await page.getByRole('option', { name: 'Пропустить', exact: true }).click()
  }
  await page.getByRole('button', { name: 'Добавить в черновик' }).click()
  expect(await page.evaluate(() => (window as unknown as { commands: {action: string}[] }).commands.some(command => command.action === 'profileSave'))).toBe(false)
  await expect(page.getByRole('heading', { name: 'Карточки и комнаты' })).toBeVisible()
  await expect(page.getByText('Несохранённые изменения')).toBeVisible()
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const saved = await page.evaluate(() => {
    const native = window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] }
    return native.commands.findLast(command => command.action === 'profileSave')!.profile.cards
  })
  expect(saved.some(card => card.name === 'Кабинет')).toBe(false)
  expect(saved.some(card => card.name === 'Торшер' || card.name === 'Пылесос')).toBe(false)
  expect(saved.find(card => card.name === 'Лампа')).toMatchObject({
    parent: 'lighting', alice: { deviceId: 'office-light', toggle: true, range: 'brightness' },
  })
  expect(saved.some(card => card.id === 'media')).toBe(true)
})
test('Alice saves typed custom commands, relative ranges and sensor-only cards', async ({ page }) => {
  const alice: AliceAccount = { connected: true, clientId: '', scenarios: [], devices: [
    { id: 'lamp', name: 'Лампа', room: '', toggle: true, ranges: [{ instance: 'channel', min: 0, max: 99, step: 1, unit: '', relative: true }], commands: [
      { type: 'color_setting', instance: 'hsv', label: 'Белый', value: { h: 0, s: 0, v: 100 } },
      { type: 'color_setting', instance: 'rgb', label: 'Красный', value: 0xff0000 },
      { type: 'color_setting', instance: 'temperature_k', label: '2700 K', value: 2700, min: 2200, max: 6500, step: 1 },
      { type: 'range', instance: 'brightness', label: 'Яркость 10%', value: 10, min: 10, max: 100, step: 5 },
      { type: 'range', instance: 'channel', label: 'Номер канала', value: 1, step: 1 },
      { type: 'toggle', instance: 'mute', label: 'Со звуком', value: false },
    ] },
    { id: 'sensor', name: 'Датчик', room: '', toggle: false, ranges: [], properties: [{ type: 'float', instance: 'humidity', label: 'Влажность', unit: '%' }] },
    { id: 'other', name: 'Другое устройство', room: '', toggle: false, ranges: [], unsupported: ['devices.capabilities.video_stream'] },
  ] }
  await page.evaluate(payload => (window as unknown as { pushNative: (message: unknown) => void }).pushNative({ type: 'state', payload }), { ...snapshot, alice })
  const select = async (label: string, name: string) => {
    await page.getByRole('combobox', { name: label, exact: true }).click()
    await page.getByRole('option', { name, exact: true }).click()
  }
  const saveBinding = async () => {
    await page.getByRole('button', { name: 'Сохранить и передать' }).click()
    return page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
      .commands.findLast(c => c.action === 'profileSave')!.profile.cards.find(c => c.id === 'media')!.alice)
  }
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByTestId('card-row-media').click()
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await select('Источник', 'Дом с Алисой')
  await select('Устройство в Доме с Алисой', 'Другое устройство')
  await expect(page.getByText(/Видеопоток камеры \(просмотр на панели недоступен\)/)).toBeVisible()
  await expect(page.getByLabel('Свойство устройства')).toHaveText('Доступность устройства')
  expect(await saveBinding()).toEqual({ deviceId: 'other', statusOnly: true })
  await select('Устройство в Доме с Алисой', 'Лампа')
  await select('Команда касания', 'Белый')
  await page.getByLabel('Цвет устройства').fill('#008000')
  expect(await saveBinding()).toEqual({ deviceId: 'lamp', range: 'channel', relative: true, tapCommand: { type: 'color_setting', instance: 'hsv', value: { h: 120, s: 100, v: 50 } } })
  await select('Команда касания', 'Красный')
  await page.getByLabel('Цвет устройства').fill('#123abc')
  expect((await saveBinding())?.tapCommand?.value).toBe(0x123abc)
  await select('Команда касания', '2700 K')
  await page.getByLabel('Цветовая температура, К').fill('5013')
  await page.getByLabel('Цветовая температура, К').press('Tab')
  expect((await saveBinding())?.tapCommand?.value).toBe(5013)
  await select('Команда касания', 'Яркость 10%')
  await page.getByLabel('Значение команды').fill('64')
  await page.getByLabel('Значение команды').press('Tab')
  expect((await saveBinding())?.tapCommand?.value).toBe(65)
  await select('Команда касания', 'Номер канала')
  await page.getByLabel('Значение команды').fill('1250')
  expect((await saveBinding())?.tapCommand?.value).toBe(1250)
  await select('Команда касания', 'Со звуком')
  expect((await saveBinding())?.tapCommand?.value).toBe(false)
  await select('Команда касания', 'Включать и выключать устройство')
  expect(await saveBinding()).toEqual({ deviceId: 'lamp', range: 'channel', relative: true, toggle: true })
  await select('Устройство в Доме с Алисой', 'Датчик')
  await select('Свойство устройства', 'Влажность · %')
  expect(await saveBinding()).toEqual({ deviceId: 'sensor', property: { type: 'float', instance: 'humidity', unit: '%' } })
  await select('Свойство устройства', 'Доступность устройства')
  expect(await saveBinding()).toEqual({ deviceId: 'sensor', statusOnly: true })
  await select('Свойство устройства', 'Влажность · %')
  expect((await saveBinding())?.statusOnly).toBeUndefined()
})
test('media opens directly into appearance and card categories use the styled menu', async ({ page }) => {
  await page.setViewportSize({ width: 1200, height: 820 })
  await page.emulateMedia({ reducedMotion: 'reduce' })
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByTestId('card-row-media').click()
  await expect(page.getByLabel('Название карточки')).toHaveCount(0)
  await expect(page.getByLabel('Расположение')).toHaveCount(0)
  await expect(page.getByRole('tab', { name: 'Значок и цвет', selected: true })).toBeVisible()
  const menu = (await page.locator('.widget-tree').boundingBox())!
  const inspector = (await page.locator('.widget-card-form').boundingBox())!
  expect(menu.y).toBeCloseTo(inspector.y)
  expect(menu.height).toBeCloseTo(inspector.height)
  await expect(page.getByRole('button', { name: /Автоматический/ })).toHaveCount(0)
  await page.screenshot({ path: 'C:/Waveshare/artifacts/widget-media-editor-preview.png', fullPage: true })
  await page.getByTestId('card-row-lighting').click()
  await expect(page.getByTestId('widget-appearance-preview').locator('svg')).toHaveAttribute('data-widget-icon', 'i-lights')
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#d97706')
  await page.getByTestId('card-row-climate').click()
  await expect(page.getByTestId('widget-appearance-preview').locator('svg')).toHaveAttribute('data-widget-icon', 'i-folder')
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#0891b2')
  await page.getByLabel('Свой цвет').fill('#123abc')
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#123abc')
  await page.getByRole('combobox', { name: 'Категория значков' }).press('ArrowDown')
  await expect(page.getByRole('option', { name: 'Все', exact: true })).toHaveAttribute('data-state', 'checked')
  await page.getByRole('option', { name: 'Свет', exact: true }).click()
  await page.getByRole('button', { name: 'Значок: Настольная лампа', exact: true }).click()
  await expect(page.getByTestId('widget-appearance-preview').locator('svg')).toHaveAttribute('data-widget-icon', 'i-desk-lamp')
  await page.screenshot({ path: 'C:/Waveshare/artifacts/widget-appearance-preview.png', fullPage: true })
})
test('per-card local icon and color choices preview, save and remain independent', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByTestId('card-row-lighting').click()
  await page.getByLabel('Поиск значка').fill('жалюзи')
  await page.getByRole('button', { name: 'Значок: Жалюзи', exact: true }).click()
  await page.getByRole('button', { name: 'Цвет: Бирюзовый', exact: true }).click()
  await expect(page.getByTestId('widget-appearance-preview').locator('svg')).toHaveAttribute('data-widget-icon', 'i-blinds')
  await expect(page.getByTestId('card-row-lighting').locator('svg[data-widget-icon]')).toHaveAttribute('data-widget-icon', 'i-blinds')
  await page.getByTestId('card-row-climate').click()
  await expect(page.getByLabel('Свой цвет')).not.toHaveValue('#14b8a6')
  await page.getByTestId('card-row-lighting').click()
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#14b8a6')
  await page.getByRole('button', { name: 'Сохранить и передать', exact: true }).click()
  const command = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: { id: string; icon: string; color?: string; kind: string }[] } }[] }).commands.findLast(c => c.action === 'profileSave')!)
  expect(command.profile.cards.find(c => c.id === 'lighting')).toMatchObject({ icon: 'i-blinds', color: '#14B8A6', kind: 'group' })
  expect(command.profile.cards.find(c => c.id === 'climate')?.color ?? '').toBe('')
})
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
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Устройство', exact: true }).click()
  const slider = page.getByRole('slider', { name: 'Яркость экрана' })
  await expect(slider).toHaveAttribute('aria-valuemin', '1')
  await slider.focus(); await slider.press('ArrowLeft')
  expect(await page.evaluate(() => (window as unknown as { commands: unknown[] }).commands.at(-1))).toMatchObject({ action: 'brightness', volume: 77 })
})
test('device preview keeps its main screen free of transport icons', async ({ page }) => {
  await expect(page.locator('.knob-preview button')).toHaveCount(0)
  await expect(page.getByRole('button', { name: 'Пуск / пауза', exact: true })).toHaveCount(1)
  await expect(page.getByText('Касание — Play/Pause. Свайп вверх — меню.')).toHaveCount(0)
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
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Устройство', exact: true }).click()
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
  await page.getByLabel('Название комнаты', { exact: true }).fill('Кабинет')
  await page.getByTestId('card-row-lighting').click()
  await page.locator('.widget-add-actions').getByRole('button', { name: 'Карточка', exact: true }).click()
  await page.getByLabel('Переименовать карточку', { exact: true }).fill('Настольная лампа')
  await page.getByLabel('Переименовать карточку', { exact: true }).press('Enter')
  await page.getByRole('button',{name:'Выключено',exact:true}).click()
  await page.getByLabel('Загрузить свой значок').setInputFiles({name:'line.svg',mimeType:'image/svg+xml',buffer:Buffer.from('<svg xmlns="http://www.w3.org/2000/svg"><line x1="0" y1="0" x2="10" y2="10"/></svg>')})
  await expect(page.getByTestId('widget-appearance-preview').locator('svg')).toHaveAttribute('data-widget-icon','custom')
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#52525b')
  await page.getByLabel('Свой цвет').fill('#596273')
  await page.getByRole('button',{name:'Включено',exact:true}).click()
  await expect(page.getByLabel('Свой цвет')).toHaveValue('#d97706')
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByRole('combobox',{name:'Действие удержания'}).click()
  await page.getByRole('option',{name:'Отправить сообщение'}).click()
  await page.getByLabel('Топик команды удержания').fill('test/scene/set')
  await page.getByLabel('Сообщение удержания').fill('evening')
  await page.getByLabel('Топик числового состояния', { exact: true }).fill('test/brightness')
  await page.getByLabel('Топик команды поворота', { exact: true }).fill('test/brightness/set')
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'Устройство', exact: true }).click()
  await page.getByLabel('Общий шаг энкодера, % диапазона', { exact: true }).fill('4')
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('combobox', { name: 'Шаг энкодера', exact: true }).click()
  await page.getByRole('option', { name: 'Свой для карточки' }).click()
  await page.getByLabel('Свой шаг, % диапазона', { exact: true }).fill('8')
  await page.getByRole('combobox', { name: 'Действие', exact: true }).click()
  await page.getByRole('option', { name: 'Включить / выключить' }).click()
  await page.getByLabel('Топик состояния Вкл / Выкл', { exact: true }).fill('test/power')
  await page.getByLabel('Топик включения', { exact: true }).fill('test/power/set')
  await page.getByLabel('Сообщение включения', { exact: true }).fill('{"power":true}')
  await page.getByRole('combobox', { name: 'Стартовый экран' }).click()
  await page.getByRole('option', { name: 'Настольная лампа', exact: true }).click()
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'MQTT', exact: true }).click()
  await page.getByLabel('Адрес брокера', { exact: true }).fill('192.168.1.10')
  await page.getByLabel('Пароль MQTT', { exact: true }).fill('test-only-secret')
  await page.getByRole('button', { name: 'Сохранить и передать', exact: true }).click()
  const command = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { room: string; start: string; cards: { id: string }[]; encoderStepPercent: number }; broker: { password: string } }[] }).commands.at(-1)!)
  expect(command.action).toBe('profileSave'); expect(command.profile.room).toBe('Кабинет')
  expect(command.profile.encoderStepPercent).toBe(4)
  expect(command.profile.cards.find(c => c.id === command.profile.start)).toMatchObject({
    parent: 'lighting', offArtData:'EEmm', offColor:'#596273', stepPercent: 8, mqtt: { holdTopic:'test/scene/set',holdPayload:'evening',rangeState: 'test/brightness', rangeCommand: 'test/brightness/set',
      tapMode: 'toggle', tapState: 'test/power', onTopic: 'test/power/set', onPayload: '{"power":true}' },
  })
  expect(command.broker.password).toBe('test-only-secret')
  await expect(page.getByLabel('Пароль MQTT', { exact: true })).toHaveValue('')
  expect(await page.evaluate(() => localStorage.length)).toBe(0)
  await page.screenshot({ path: 'C:/Waveshare/artifacts/widget-editor-preview.png', fullPage: true })
})
test('room editor moves cards into and out of groups and blocks parent cycles', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByTestId('card-row-lighting').click()
  await page.locator('.widget-add-actions').getByRole('button', { name: 'Группа', exact: true }).click()
  await page.getByLabel('Переименовать карточку', { exact: true }).fill('Рабочий свет')
  await page.getByLabel('Переименовать карточку', { exact: true }).press('Enter')
  const group = page.getByTestId('card-row-lighting')
  const nested = group.locator('..').getByText('Рабочий свет', { exact: true }).locator('xpath=ancestor::div[@draggable="true"][1]')
  await expect(nested).toBeVisible()
  await group.dragTo(nested)
  await expect(nested).toBeVisible()
  const media = page.getByTestId('card-row-media')
  await media.dragTo(group)
  await expect(group.locator('..').getByTestId('card-row-media')).toBeVisible()
  await media.dragTo(page.getByTestId('card-row-climate'), { targetPosition: { x: 70, y: 2 } })
  await expect(group.locator('..').getByTestId('card-row-media')).toHaveCount(0)
  await page.getByTestId('card-row-lighting').click()
  await expect(page.getByLabel('Название карточки')).toHaveCount(0)
  await expect(page.getByLabel('Расположение')).toHaveCount(0)
  await page.getByRole('button', { name: 'Удалить карточку', exact: true }).click()
  await expect(page.getByRole('alert')).toContainText('Сначала переместите')
})
test('failed profile acknowledgement preserves dirty draft and entered secret', async ({ page }) => {
  await page.evaluate(() => { (window as unknown as { rejectProfileSave: boolean }).rejectProfileSave = true })
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByLabel('Название комнаты', { exact: true }).fill('Несохранённая')
  await page.getByRole('navigation', { name: 'Разделы' }).getByRole('button', { name: 'MQTT', exact: true }).click()
  await page.getByLabel('Пароль MQTT', { exact: true }).fill('test-only-unsaved')
  await page.getByRole('button', { name: 'Сохранить и передать', exact: true }).click()
  await expect(page.getByRole('alert')).toContainText('Профиль не принят')
  await expect(page.getByLabel('Пароль MQTT', { exact: true })).toHaveValue('test-only-unsaved')
  await expect(page.getByText('Несохранённые изменения', { exact: true })).toBeVisible()
  await expect(page.getByRole('button', { name: 'Передать повторно', exact: true })).toBeDisabled()
})

test('page transitions preserve the room draft and respect reduced motion', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByLabel('Название комнаты', { exact: true }).fill('Мой кабинет')
  await page.getByRole('button', { name: 'Микшер', exact: true }).click()
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await expect(page.getByLabel('Название комнаты', { exact: true })).toHaveValue('Мой кабинет')
  expect(await page.locator('.page-transition:not([hidden])').evaluate(element => getComputedStyle(element).animationName)).toBe('page-enter')
  await page.emulateMedia({ reducedMotion: 'reduce' })
  expect(await page.locator('.page-transition:not([hidden])').evaluate(element => getComputedStyle(element).animationName)).toBe('none')
})

test('media palette colors muted sliders and the preview and saves as a pair', async ({ page }) => {
  const payload={...snapshot,mediaColors:'33AA88894455',channels:snapshot.channels.map(c=>({...c,muted:true}))}
  await page.evaluate(payload=>(window as unknown as {pushNative:(value:unknown)=>void}).pushNative({type:'state',payload}),payload)
  await expect(page.locator('.ring-value')).toHaveCSS('stroke','rgb(137, 68, 85)')
  await expect(page.locator('[data-channel="master"] [data-slot="slider-range"]')).toHaveCSS('background-color','rgb(137, 68, 85)')
  await page.getByRole('button',{name:'Настройки мультимедиа'}).click()
  await page.getByLabel('Звук выключен',{exact:true}).fill('#dd3366')
  await page.getByRole('button',{name:'Сохранить цвета'}).click()
  expect(await page.evaluate(()=>(window as unknown as {commands:unknown[]}).commands.at(-1))).toMatchObject({action:'mediaColors',colors:'33AA88DD3366'})
})

test('switch devices hide range controls and preserve the numeric binding when switching back', async ({page})=>{
  await page.getByRole('button',{name:'Карточки и комнаты',exact:true}).click()
  await page.getByRole('button',{name:'Карточка',exact:true}).click()
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByLabel('Топик числового состояния').fill('test/dimmer')
  const type=page.getByRole('combobox',{name:'Тип устройства'})
  await type.click()
  await page.getByRole('option',{name:'Выключатель (Вкл / Выкл)'}).click()
  await expect(page.getByRole('heading',{name:'Поворот кольца'})).toHaveCount(0)
  await page.getByLabel('Топик состояния Вкл / Выкл').fill('test/switch')
  await page.getByLabel('Топик включения').fill('test/switch/set')
  await page.getByRole('button',{name:'Сохранить и передать'}).click()
  const saved=await page.evaluate(()=>(window as unknown as {commands:{action:string;profile:{cards:unknown[]}}[]}).commands.findLast(c=>c.action==='profileSave')!.profile.cards.at(-1))
  expect(saved).toMatchObject({mqtt:{controlType:'switch',tapMode:'toggle',tapState:'test/switch',onTopic:'test/switch/set'}})
  await type.click()
  await page.getByRole('option',{name:'Регулятор',exact:true}).click()
  await expect(page.getByLabel('Топик числового состояния')).toHaveValue('test/dimmer')
})

test('media card saves independent muted artwork and touch actions',async({page})=>{
  await page.getByRole('button',{name:'Карточки и комнаты',exact:true}).click()
  await page.getByTestId('card-row-media').click()
  await page.getByRole('button',{name:'Без звука',exact:true}).click()
  await page.getByRole('button',{name:'Значок: Жалюзи',exact:true}).click()
  await page.getByLabel('Свой цвет').fill('#596273')
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByRole('combobox',{name:'Касание экрана'}).click()
  await page.getByRole('option',{name:'Следующий трек'}).click()
  await page.getByRole('combobox',{name:'Долгое удержание'}).click()
  await page.getByRole('option',{name:'Без действия'}).click()
  await page.getByRole('button',{name:'Сохранить и передать'}).click()
  const card=await page.evaluate(()=>(window as unknown as {commands:{action:string;profile:{cards:{id:string}[]}}[]}).commands.findLast(c=>c.action==='profileSave')!.profile.cards.find(c=>c.id==='media'))
  expect(card).toMatchObject({offColor:'#596273',offIcon:'i-blinds',mediaTap:'next',mediaHold:'none'})
})

test('sensor binding shows only the reading and sends no command fields', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('button', { name: 'Карточка', exact: true }).click()
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByRole('combobox', { name: 'Тип устройства' }).click()
  await page.getByRole('option', { name: 'Датчик', exact: true }).click()
  await expect(page.getByRole('heading', { name: 'Поворот кольца' })).toHaveCount(0)
  await expect(page.getByLabel('Действие удержания')).toHaveCount(0)
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  await expect(page.getByRole('alert')).toContainText('Укажите топик показания')
  await page.getByLabel('Топик показания').fill('lab/temperature')
  await page.getByLabel('Единица измерения').fill('°C')
  await page.getByRole('combobox', { name: 'Знаков после запятой' }).click()
  await page.getByRole('option', { name: '2', exact: true }).click()
  await page.getByRole('switch', { name: 'Показывать шкалу' }).click()
  await page.getByLabel('Минимум', { exact: true }).fill('-20')
  await page.getByLabel('Максимум', { exact: true }).fill('-30')
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  await expect(page.getByRole('alert')).toContainText('Проверьте диапазон')
  await page.getByLabel('Максимум', { exact: true }).fill('50')
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const card = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
    .commands.findLast(command => command.action === 'profileSave')?.profile.cards.at(-1))
  expect(card).toMatchObject({ mqtt: { rangeState: 'lab/temperature' }, unit: '°C', min: -20, max: 50, sensor: { decimals: 2, scale: true } })
  expect(card?.mqtt?.rangeCommand).toBeUndefined()
})

test('a local demo dimmer saves zero brightness without switch or MQTT fields', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('button', { name: 'Карточка', exact: true }).click()
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByRole('combobox', { name: 'Источник' }).click()
  await page.getByRole('option', { name: 'Демонстрация', exact: true }).click()
  await page.getByRole('combobox', { name: 'Тип устройства' }).click()
  await page.getByRole('option', { name: 'Диммируемый свет', exact: true }).click()
  await page.getByLabel('Начальная яркость, %').fill('0')
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const card = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
    .commands.findLast(command => command.action === 'profileSave')?.profile.cards.at(-1))
  expect(card).toMatchObject({ demoBrightness: 0, min: 0, max: 100, unit: '%' })
  expect(card?.demoInitialOn).toBeUndefined()
  expect(card?.mqtt).toBeUndefined()
})

test('demo thermostat saves current and target temperatures separately', async ({ page }) => {
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('button', { name: 'Карточка', exact: true }).click()
  await page.getByRole('tab', { name: 'Привязка' }).click()
  await page.getByRole('combobox', { name: 'Источник' }).click()
  await page.getByRole('option', { name: 'Демонстрация', exact: true }).click()
  await page.getByRole('combobox', { name: 'Тип устройства' }).click()
  await page.getByRole('option', { name: 'Термостат', exact: true }).click()
  await page.getByLabel('Текущая температура, °C', { exact: true }).fill('19.7')
  await page.getByLabel('Начальная целевая температура, °C', { exact: true }).fill('22.5')
  await page.getByRole('button', { name: 'Сохранить и передать' }).click()
  const card = await page.evaluate(() => (window as unknown as { commands: { action: string; profile: { cards: WidgetCard[] } }[] })
    .commands.findLast(command => command.action === 'profileSave')?.profile.cards.at(-1))
  expect(card).toMatchObject({ kind: 'climate', thermostat: { current: 19.7, target: 22.5 }, min: 10, max: 35, step: 0.5, unit: '°C' })
})

test('long card names fit the inspector and remain readable in the startup dropdown', async ({ page }) => {
  await page.setViewportSize({ width: 820, height: 760 })
  await page.getByRole('button', { name: 'Карточки и комнаты', exact: true }).click()
  await page.getByRole('button', { name: 'Карточка', exact: true }).click()
  const name = 'W'.repeat(48)
  await page.getByLabel('Переименовать карточку').fill(name)
  await page.getByLabel('Переименовать карточку').press('Enter')
  const heading = page.getByRole('heading', { name })
  expect(await heading.evaluate(el => el.scrollWidth <= el.clientWidth)).toBe(true)
  const startup = page.getByRole('combobox', { name: 'Стартовый экран' })
  await startup.click()
  const option = page.getByRole('option', { name })
  expect(await option.evaluate(el => el.scrollWidth <= el.clientWidth)).toBe(true)
  await option.click()
  await expect(startup).toHaveAttribute('title', name)
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(820)
})

test('media emoji rows are bounded RGB565 images and plain rows fall back to text', async ({ page }) => {
  const rows = await page.evaluate(() => {
    const renderer = (window as unknown as { renderMediaRows: (title: string, artist: string) => (string | null)[] }).renderMediaRows
    const samples = renderer('👩‍💻 Живой концерт', '🎵 Музыкант')
    const blank = renderer('Обычный трек', 'Исполнитель')
    return { blank, rows: samples.map(row => {
      const pixels = atob(row ?? '')
      let colors = 0
      for (let index = 0; index < pixels.length; index += 2) {
        const value = (pixels.charCodeAt(index) << 8) | pixels.charCodeAt(index + 1)
        const rgb = [((value >>> 11) & 31) * 255 / 31, ((value >>> 5) & 63) * 255 / 63, (value & 31) * 255 / 31]
        if (Math.max(...rgb) - Math.min(...rgb) > 24) colors++
      }
      return { bytes: pixels.length, colors }
    }) }
  })
  expect(rows.blank).toEqual([null, null])
  expect(rows.rows.map(row => row.bytes)).toEqual([12480, 12096])
  if (process.platform === 'win32') for (const row of rows.rows) expect(row.colors).toBeGreaterThan(20)
})

test('battery indicator uses device telemetry and clears on disconnect', async ({page})=>{

  const update=async(connected:boolean, batteryPercent:number|null, externalPower:boolean)=>{
    await page.evaluate(({snapshot,connected,batteryPercent,externalPower})=>{
      const s=snapshot as {connection:Record<string,unknown>};
      Object.assign(s.connection,{connected,batteryPercent,externalPower});
      (window as unknown as {pushNative:(m:unknown)=>void}).pushNative({type:'state',payload:s});
    },{snapshot,connected,batteryPercent,externalPower})
  }
  await update(true,15,false)
  await expect(page.getByLabel('Питание: 15 %')).toHaveAttribute('data-low','true')
  await update(true,null,true)
  await expect(page.getByLabel('Питание: USB')).toBeVisible()
  await update(false,null,false)
  await expect(page.locator('.battery-level')).toHaveCount(0)
})
