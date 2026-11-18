# Experimental induction electricity meter

Branch: `codex/electric-meter`. Isolated from the working room/mixer checkout.
This is a visual prototype using simulated data, with three swipeable cards:
electricity, cold water and hot water. It does not measure real utilities.

## Preview

Run `node experiments/electric-meter/serve.cjs` and open http://127.0.0.1:4186.
The page works locally with no CDN, cloud or MQTT dependency. The load slider,
presets and tap toggle control the simulation; wheel input over the face stands
in for the hardware encoder. `verify.cjs` exercises motion, energy accumulation,
the settled zero-load stop and narrow-window layout through Playwright.

The dial face is a generated photorealistic static backplate. Odometer numerals,
two hands and the traveling disk mark are separate runtime elements. The first
five barrels are whole kWh and the three red barrels are thousandths. The disk
constant is 600 revolutions/kWh, so power in kW divided by six gives rev/second.
Current is simulated at unity power factor, I=P/U. Load changes ease over 450ms.
Zero load settles to zero rather than running a decorative loop forever.

## Knob experiment

The branch boots directly into the electricity card. Horizontal swipes cycle
electricity → cold → hot → electricity; the reverse direction cycles backward.
Clockwise encoder movement adds 0.1kW (electricity) or 0.2L/min (water)
per detent, counterclockwise subtracts it, bounded 0..8kW or 0..20L/min.
Tap toggles zero/last
load. The displayed energy starts at 1284.762kWh on each boot and is not persisted.
These controls do not write MQTT values or alter PC audio. Existing pairing,
room profiles and broker credentials are retained. Normal firmware can be restored
over the same authenticated OTA endpoint.

The 360px RGB565 backplate occupies 259200 flash bytes, with no per-frame raster
generation or incoming icon stream. The needles, roller text and disk mark reuse
LVGL objects; unchanged digits/positions are not invalidated. A 25ms simulation
gate is a requested cadence, not a guaranteed display frame rate. The physical
panel/SPI throughput still limits visible FPS. Sleep, wake, brightness and OTA
remain handled by the existing platform.

`export-backplate.ps1` exports the source PNG to the C image descriptor, using
byte-swapped RGB565 for the existing LVGL configuration. `electric_digits_27.c`
is a small numeric font subset. No cloud credentials are needed at runtime.

## Visual references and generation

Physical construction reference: [SO-I446 disassembly and photographs](https://pretich.com/articles.php?article_id=373),
[induction electricity meter photograph](https://commons.wikimedia.org/wiki/File:Induction_electric_meter.JPG).
The user's supplied watch-face screenshot guided the compact circular layout.
The design uses its own title and arrangement, not a photograph of an actual meter.

Generated with the built-in image generation tool. Prompt specification: straight-on
orthographic photorealistic circular induction electricity meter backplate; aged
ivory enamel, bakelite rim, glass highlights, machined screws, deep five-black /
three-red empty barrel compartments, two needleless analog scales, blank disk
slot, Cyrillic technical printing. Layout reserved exact runtime overlay regions
within 360×360: dials near the top, register across the middle, power below it,
disk slot near the bottom. No hands or numerals baked into the moving regions.
Source: `realistic-face.png`; all project assets are checked out locally.

## Verification on 2026-11-17

Built with the existing Arduino toolchain; initial authenticated OTA app0→app1,
then the color-corrected build app1→app0 as `MediaKnob-0.11.1-electric-demo`.
Flash:1668006/3145728 bytes (53%);
static RAM:141888/327680 bytes. SHA256:
`3E99D31CC8E0687681E86B894D1F86300F319BE16BAC872F0EED3FA9DAB02E15`.
Rebuild in this linked checkout with `./experiments/electric-meter/build.ps1 -ToolRoot C:/Waveshare`.

Browser smoke passed for energy/phase progression, I=P/U, settling to zero,
stopped energy/disk, no page errors, and 390px layout. HardwareProbe passed
against the real knob: target2.2kW settles, frames/energy progress, zero load
stops both energy/disk, no display errors and original room profile hash matches.
Sample free internal heap73760, minimum62988, PSRAM6739140, LVGL free29812 bytes.
Read-only code review found no substantial issues. Physical smoothness and visual
matching are ultimately judged on the actual panel; diagnostics do not certify FPS.

The stable0.10.13 image was retained in ignored `artifacts/stable-0.10.13.bin`.
Companion was restarted from its existing directory with --wifi and confirmed
connected to the experimental firmware. Normal room controls are inactive during
this demo; the existing room profile and credentials remain in NVS. Demo energy
resets on reboot. No real meter is linked, no actual billing value is changed.

The user's physical-panel check revealed a blue cast in the first build. Root
cause: PowerShell left shifts on System.Drawing byte channels truncated high bits
before the OR expression widened. Byte-channel (235,228,209) yielded003A instead
ofEF3A. Conversion now widens inputs to Int32 before any shift. Every export
checks redF800/green07E0/blue001F/whiteFFFF/warm-enamelEF3A. The regenerated actual
asset contains259200 bytes and enamel sample(90,220) isD656 with R5=26,G6=50,B5=22.
No global panel color settings or unrelated images were changed.

## CONNECT title — 0.11.2

The top title was changed to CONNECT with a localized built-in image-generation
edit. Source asset: `connect-face.png`; original `realistic-face.png` retained.
Final edit prompt: replace only the centered Cyrillic title with uppercase CONNECT
in the same vintage black serif style; preserve geometry, materials, warmth,
empty moving regions and every other inscription. The browser and firmware export
now use the edited source. Rendered preview was visually checked with dynamic
overlays; browser smoke and RGB565 checks pass. Build sizes remain unchanged.
Application SHA256:8171DBDB5985A28729287C4D7079D630B162E389BFBD50392267161448EF64CE.

## Three utility cards — 0.12.0-meter-demo

Added `cold-face.png` and `hot-face.png`, generated with the built-in image tool
from the CONNECT backplate. Prompt specification: matching photorealistic vintage
water meter; blue/red enamel bezel, warm ivory face, CONNECT and cold/hot title,
m³ barrels, flow/temperature dials, flow readout and 1rev/L turbine slot. Preserve
the precise existing empty moving-region coordinates for shared overlays.
All three assets use the tested wide-integer RGB565 converter and stay in flash.
The two additional backgrounds add518400 image bytes, without allocating bitmap
buffers or new LVGL scenes during a swipe. Build:2187750/3145728 flash (69%),
142016/327680 static RAM. SHA256:
2C7AF855EF94B4972A25715D41898C1E0C309A31FE47619C1D953BE091BF49D7.

Three independent MeterState objects advance continuously, including off-screen.
Water total integration: L/min × seconds /60000 → m³; turbine rev/s=flow/60.
Initial water values: cold128.347m³ at6.2L/min and12°C, hot86.912m³ at3.5L/min
and58°C. Values remain demo-only and reset on reboot. Swiping never resets a card
or changes its target. Ring input changes only the selected card. Both firmware
and preview retain moved/handled flags for each contact, including an outward
then returning drag, so swipe attempts cannot toggle flow accidentally.

Browser tests cover forward wrap, backward wrap, outward/return swipe, independent
targets, water accumulation, zero flow and 390px layout. Read-only review found
and corrected the preview's original release-only swipe recognition. Firmware
uses the existing TouchPolicy and wake filters. Existing profiles and MQTT
credentials are retained; the demo still does not send commands to real devices.

Authenticated OTA app1→app0 and reconnect confirmed. HardwareProbe passed on all
three real display cards: independent targets, increasing totals, settled zero
stop, original profile hash unchanged, displayFlushErrors0. Sample freeHeap72148,
PSRAM6739148, minFreeHeap62552. Companion restarted with the original --wifi and
working directory; native UI report confirms connected and0.12.0-meter-demo.

## Dark instrument style — 0.13.0-dark-meter-demo

Reworked all three faces from the user's dark watch reference: charcoal instrument
plate, off-white etched fine frames, recessed black drums, red fractional frame,
compact analog scales and a metallic disk slot with outlined directional arrows.
CONNECT remains the title. Cold/hot differ through the small blue/red bottom tag.
Project assets: `dark-electric-face.png`, `dark-cold-face.png`, `dark-hot-face.png`.
Generated with the built-in image tool from the supplied reference; previous
ivory assets retained. Prompt specification: front-on circular black instrument
face only, tiny upper needleless dials, eight empty mechanical barrel slots,
last-three red frame, outlined empty telemetry cells, silver unmarked disk slot,
bottom CONNECT technical tag. Water siblings retain geometry while replacing
units/markings with m³, L/min, °C and bar. No runtime values baked into images.

Runtime overlays were repositioned to match the generated artwork: gauge centers
(134,77)/(225,77), register window(56,119,236,41), independent barrel centers,
power/flow readout and two new small telemetry fields, disk window(89,264,180,16).
Warm-white hands and numeric Montserrat subset replace the previous dark hands
and serif digits. Electricity telemetry is simulated voltage/current; water is
temperature12/58°C and demo pressure3.20bar. All inputs and independent meter
integration are unchanged. Browser smoke and visual review of complete overlays
passed. Arduino build:2188066 flash (69%),142056 static RAM (43%).

The physical-panel check found two overlay alignment issues. Register glyphs have
20px line height in a41px window; the old1px rest offset put them9px above center.
Version0.13.1 computes the rest offset from the actual font height (10px), and
compensates individual glyph advance/bounding-box offsets for visible centering.
The power/flow field now uses a numeric-only14px font with actual10px line height,
centered and clipped inside its114×13px inner window. Diagnostics expose
demoRegisterRestOffset, demoValueFontHeight and demoValueFits. Browser values
were reduced correspondingly. Backplate generation leaves identical C files
untouched to avoid recompiling all three rasters for a typography-only change.

0.13.1 build:2189158/3145728 flash,142072/327680 static RAM. SHA256:
83A566B1D6FAC0798688609B7427CF99D3958E557626199281AC35F4D0BE5EE1.
The numerical glyph metric check confirms all ten visible boxes are centered
within half a pixel; value font actual height10 fits13px; register rest offset10.
Authenticated OTA0.13.0 app1→app0, reconnect confirmed. HardwareProbe0.13.1
confirms native demoValueFitsTrue, font height10, register restY10; all three
meter integration/zero-stop cases and original profile hash checks PASS.
displayFlushErrors0, sampled freeHeap71676, PSRAM6739148. Companion restarted
with existing --wifi/working directory and confirms connected to0.13.1.

## Honeycomb overview — 0.14.3

Swipe down opens the Apple Watch style overview of all profile cards plus the
three meters. Finger pans with inertia; ring zooms; tapping enters a device
directly. Details, references and measured performance are in
[docs/honeycomb-overview.md](../../docs/honeycomb-overview.md).
The overview uses local original vector glyphs and cached PSRAM sprites, without
requiring the PC. Live MQTT controls are again polled in every view. Earlier
single-demo routing restrictions above apply to0.13 and older experiment versions.

Final0.14.3 OTA app1→app0 and authenticated reconnect passed. Read-only final smoke
confirms live cached profile, unchanged profile hash, MQTT connected and no display
errors. Companion restarted with its original --wifi/working directory, responding
and connected to0.14.3. The original room, bindings and protected PC store remain
unchanged. No commit or push was performed for this work.
