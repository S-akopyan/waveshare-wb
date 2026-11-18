# Widget platform 0.9

Approved direction: room profiles, nested groups and direct device cards, selectable startup card, standalone Wiren Board MQTT and existing PC media. Preserve MediaKnob 0.8.5 media visuals, clockwise volume increase, 80-degree arc gap, peanut controls, brightness persistence, OTA and pairing.

## Profile and protocol contract

Profile JSON uses camelCase keys: `{v:1,room:"Кабинет",start:"media",cards:[{id:"media",parent:"",kind:"media",name:"Мультимедиа",icon:"music",device:"",control:"",min:0,max:100,step:1,unit:"%"}],broker:{host:"",port:1883,username:"",password:""}}`.

Kinds: group, media, light, climate, scenario. parent empty means root. IDs are ASCII letters/digits/_/- up to 24 chars, unique; parent references groups only; no cycles, max depth 6, max 100 cards (including groups), max UTF8 envelope 128 KiB. name and room 1–48 UTF8 bytes. start references an existing card (group or leaf). MQTT device/control IDs forbid slash, wildcard and control characters, up to 96 UTF8 bytes each; command topic is `/devices/{device}/controls/{control}/on`, state topic lacks /on. light min/max default 0/100; climate supports a configurable numeric setpoint range; scenario publishes 1. An unbound/offline device shows unavailable and cannot pretend success. Broker port 1..65535; host <=253 chars, credentials <=128 UTF8 bytes. Default profile: root media plus empty lighting/climate groups; startup media.

Transfer through existing authenticated connection: `profile_begin` with version=1, bytes, value=first16hex SHA256(payload bytes), transfer=32hex; `profile_chunk` with matching value/transfer, offset and base64 data (768 bytes per chunk); `profile_end` matching value/transfer. Device verifies complete bytes/hash and validates graph before atomic persistence as NVS blob, then `profile_ack` with value/transfer. Last valid profile survives failed transfer/reboot. `/info` adds profileHash, profileRoom, profileStart, currentCard, launcherOpen; credentials are never included. `/profile` authenticated GET returns profile WITHOUT broker password (for hardware smoke check), if useful. No arbitrary remote code or URLs.

## Navigation

On media main screen: down opens card launcher; if peanut menu is open, down closes peanut first. Up opens peanut; left/right retain app mixer selection, including while peanut is open. Launcher: ring/left/right moves selection, tap opens group or leaf; down goes to parent, root down returns to active leaf. Show a Back item in subgroups. Leaf control: ring adjusts active parameter, tap toggles light / triggers scenario / no blind climate toggle. Down opens launcher, up may open local actions. Persist startup card, not transient navigation. Existing gesture thresholds and swipe/tap cancellation remain. New card UI uses native LVGL/vector icons and one active overlay, no React/browser on device.

## Settings/editor and services

PC shadcn UI adds room/profile editor: create/edit/delete/reorder cards, parent group, direct device binding, start card, broker credentials with masked password; save and send with confirmation. Password is never returned in frontend state; blank password input preserves saved secret and an explicit clear action removes it. PC store uses DPAPI with atomic file replace. Existing single paired knob gets an individual profile by DeviceId; data model accommodates additional knobs later. Full simultaneous multi-knob connection management is a separate runtime extension.

Home cards work directly ESP32 ↔ MQTT when PC is off; PC supplies media only. Broker reconnect/socket work must not block LVGL/knob loop: separate task/queue or equivalent bounded nonblocking implementation. Subscribe only needed bindings, bounded messages and queues, explicit unavailable state on disconnect. Configuration can be sent from PC; credentials remain local/paired device, no repository secrets. MQTT integration is tested with a local disposable broker and real knob, since user's WB connection details are not provided.

## Acceptance

Baseline commit 4621227 is preserved on main and private GitHub. Validate malformed profiles, graph cycles/dangling references, bounds, secret redaction, atomic persistence and protocol framing. Browser tests cover editor/start selection/password handling. Firmware builds; real OTA, profile ACK/default persistence, group/direct startup and real MQTT read/write via local test broker are exercised. Restart companion after publish and verify real UI/connection. No demo device may masquerade as user's actual light/climate.
