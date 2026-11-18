// Holds synthetic Wiren Board channels in a unique MQTT namespace for the panel probe.
import { randomBytes } from 'node:crypto'
import http from 'node:http'
import net from 'node:net'
import { createRequire } from 'node:module'
import { pathToFileURL } from 'node:url'
import path from 'node:path'

const [mode, host] = process.argv.slice(2)
if (!['wb', 'local'].includes(mode) || !host) throw new Error('Usage: node tools/widget-mqtt-matrix-broker.mjs wb|local <broker-IP>')
const deps = path.resolve(process.env.WAVESHARE_MQTT_TEST_DEPS ?? '.tools/mqtt-test')
const require = createRequire(path.join(deps, 'package.json'))
const mqtt = require('mqtt')
const prefix = '/devices/waveshare-matrix-' + randomBytes(6).toString('hex') + '/controls/'
const port = mode === 'wb' ? 1883 : 18884
const username = mode === 'local' ? 'widget-test' : ''
const password = mode === 'local' ? 'temporary-local-test' : ''
let tcp, broker
if (mode === 'local') {
  const { Aedes } = await import(pathToFileURL(path.join(deps, 'node_modules/aedes/aedes.js')))
  broker = await Aedes.createBroker()
  broker.authenticate = (_client, user, pass, cb) => cb(null, user === username && pass?.toString() === password)
  tcp = net.createServer(broker.handle)
  await new Promise((resolve, reject) => { tcp.once('error', reject); tcp.listen(port, '0.0.0.0', resolve) })
}
const client = await mqtt.connectAsync(`mqtt://${mode === 'wb' ? host : '127.0.0.1'}:${port}`, {
  username: username || undefined, password: password || undefined, connectTimeout: 5000, reconnectPeriod: 0,
})
const initial = { Brightness: '37', Setpoint: '21.5', Range: '40', Observe: '16', Toggle: 'idle',
  ComboRange: '24', ComboToggle: '0', Shared: '0', Invalid: 'unknown' }
const commands = []
const retained = new Set(Object.keys(initial))
const publish = (channel, payload) => client.publishAsync(prefix + channel, payload, { qos: 1, retain: true })
const echoes = {
  'Brightness/on': value => ['Brightness', value], 'Setpoint/on': value => ['Setpoint', value],
  'Range/on': value => ['Range', value], 'Toggle/on': () => ['Toggle', 'running'],
  'Toggle/off': () => ['Toggle', 'idle'], 'ComboRange/on': value => ['ComboRange', value],
  'ComboToggle/on': value => ['ComboToggle', value], 'Shared/on': value => ['Shared', value],
}
client.on('message', (topic, message, packet) => {
  if (packet.retain || !topic.startsWith(prefix)) return
  const relative = topic.slice(prefix.length)
  if (!relative.includes('/')) return
  const payload = message.toString()
  commands.push({ topic, payload })
  const echo = echoes[relative]?.(payload)
  if (echo) void publish(...echo).catch(error => { console.error(error.message); process.exitCode = 1 })
})
await client.subscribeAsync(prefix + '#', { qos: 1 })
for (const [channel, value] of Object.entries(initial)) await publish(channel, value)
const health = http.createServer((request, response) => {
  if (request.url === '/status') {
    response.setHeader('Content-Type', 'application/json')
    response.end(JSON.stringify({ host, port, username, password, prefix, commands }))
  } else if (request.method === 'POST' && request.url === '/external-state') {
    const external = { Observe: '51', Toggle: 'running', Shared: '1', Brightness: '' }
    void Promise.all(Object.entries(external).map(([channel, value]) => publish(channel, value))).then(
      () => response.end('OK'),
      () => { response.statusCode = 502; response.end('MQTT publish failed') },
    )
  } else if (request.method === 'POST' && request.url === '/shutdown') {
    response.end('OK')
    void shutdown()
  } else {
    response.statusCode = 404
    response.end()
  }
})
await new Promise((resolve, reject) => { health.once('error', reject); health.listen(18886, '127.0.0.1', resolve) })
console.log(`Fixture ready on ${mode} broker ${host}:${port}`)
let closing = false
async function shutdown() {
  if (closing) return
  closing = true
  for (const channel of retained) await publish(channel, '')
  await client.endAsync()
  if (tcp) tcp.close()
  if (broker) broker.close()
  health.close()
}
process.on('SIGINT', () => void shutdown())
process.on('SIGTERM', () => void shutdown())
