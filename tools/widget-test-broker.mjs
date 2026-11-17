// Disposable integration fixture only. Never points at real home devices.
// Setup: node .tools/npm/package/bin/npm-cli.js install --prefix .tools/mqtt-test aedes mqtt
import { Aedes } from '../.tools/mqtt-test/node_modules/aedes/aedes.js'
import net from 'node:net'
import http from 'node:http'

const host = process.argv[2] || '127.0.0.1'
const broker = await Aedes.createBroker()
const state = { commands: 0, lastTopic: '', lastValue: 0, light: 37, climate: 21.5, clients: 0, commandValues: [] }
broker.authenticate = (_client, username, password, callback) => callback(null, username === 'widget-test' && password?.toString() === 'temporary-local-test')
const publish = (name, value) => broker.publish({ topic: `/devices/codex-widget-test/controls/${name}`, payload: Buffer.from(String(value)), qos: 0, retain: true }, () => {})
broker.on('clientReady', () => { state.clients++; console.log('Fixture MQTT client ready') })
broker.on('clientDisconnect', () => { state.clients = Math.max(0, state.clients - 1) })
broker.on('clientError', () => console.log('Fixture MQTT client error'))
broker.on('publish', (packet, client) => {
  if (!client || !packet.topic.startsWith('/devices/codex-widget-test/controls/') || !packet.topic.endsWith('/on')) return
  const value = Number(packet.payload.toString())
  if (!Number.isFinite(value)) return
  state.commands++; state.lastTopic = packet.topic; state.lastValue = value
  state.commandValues.push(value); if (state.commandValues.length > 32) state.commandValues.shift()
  const name = packet.topic.split('/').at(-2)
  if (name === 'Brightness') state.light = value
  if (name === 'Setpoint') state.climate = value
  setTimeout(() => publish(name, value), 120) // Model a delayed driver/device confirmation.
})
const tcp = net.createServer(broker.handle)
tcp.listen(18884, host, () => console.log(`Fixture MQTT listening ${host}:18884`))
publish('Brightness', state.light); publish('Setpoint', state.climate)
const health = http.createServer((request, response) => {
  if (request.method === 'POST' && request.url === '/shutdown') {
    response.end('OK'); broker.close(() => { tcp.close(); health.close(); process.exit(0) }); return
  }
  if (request.url === '/status') { response.setHeader('Content-Type', 'application/json'); response.end(JSON.stringify(state)); return }
  response.statusCode = 404; response.end()
})
health.listen(18885, '127.0.0.1')
