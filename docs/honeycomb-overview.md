# Honeycomb overview

## Device islands in 0.15

In 0.15.9, the overview keeps the honeycomb and separates groups by translating each group as a whole. The closest group-to-group gap targets 20 layout units, twice the 10-unit gap between adjacent icons in a group. At closer zoom the centered group scales together, with animated emphasis when focus changes. Neighboring groups shrink, and the close-up caption selects a device only from the active group.

In 0.15.6, group members occupy adjacent positions on one staggered honeycomb lattice. A small outward offset separates neighboring groups. The ten-device room uses a compact 3–4–3 layout with its single-card media group at the edge. The focus ring caches circle scanline endpoints for the current radius, so moving the canvas draws only two short spans per row.

In 0.15.5, four islands are arranged in two staggered pairs. The small media island sits beside the first device group. The spacing between pairs is reserved from their actual bounds, so all four islands stay separate without arranging them around a single center icon.

In 0.15.4, close zoom highlights the device nearest the center with a thin outline and shows its name in the caption. The group caption returns on zoom out. Separate entry and exit thresholds keep the caption stable during zoom, and a small distance margin prevents flicker between nearby devices. Island spacing is 22 scene units, compared with about 6 units between adjacent icons in an island.

In 0.15.2, islands are offset around the center rather than packed into rows. A single caption at the bottom follows the nearest island, with a small distance margin to prevent flicker. Tapping it centers and zooms that island. Camera limits are expressed in scene coordinates, so zoom does not displace a centered group. The overview uses 112px source sprites for a maximum 112px icon diameter. The RGB565 gradient uses ordered dithering before entering the existing scale cache.

The overview now groups control cards by their nearest profile parent. A root card joins its category. Parent groups are represented by headings, and empty groups are skipped. Tapping a heading focuses its island. Tapping an icon opens the control directly. The overview begins at a fit-to-content scale and remembers the camera on return. Swipe down to open it and turn the ring to zoom.

The RGB565 renderer stores up to 24 scaled sprites in PSRAM for repeated large-icon draws. Entries are keyed by card and diameter and are invalidated when the sprite changes. Cached rows use a bounded copy path and transitions retain the existing interpolation and compositing.

The meter experiment is archived under `experiments/electric-meter/firmware-widget`. The local preview serves device islands at `/` and the separate meter experiment at `/meters`. The rest of this document records the earlier 0.14 design and measurements.

The implementation targets the classic free-panning Apple Watch app grid on the
existing360px round LVGL8.4 display. References:

- [Apple: Organize apps](https://support.apple.com/en-tm/guide/watch/apd3cd8641c2/watchos)
- [LVGL: Recreating the Apple Watch Bubble Component](https://lvgl.io/blog/tutorial-recreating-apple-watch-bubble-component)
- [LVGL_Demos](https://github.com/suijunqiang/LVGL_Demos), a9.3 demo rather than a drop-in8.4 dependency.

The app-grid behavior is implemented locally, with original project icon artwork.
No Apple icon assets or third-party source modules were copied. This is an
adaptation to different screen/input hardware, not a claim of identical watchOS
rendering or frame timing.

## Operation

Swipe down from a meter, WB device or normal media screen to open the overview.
If the media transport dock is open, the first down swipe closes that dock.
Pan the field with one finger. Clockwise ring movement zooms in; counterclockwise
zooms out, between0.35× and2×. Zooming out fits all configured entries.

Tap a bubble to enter its meter or live widget directly. Group bubbles focus their
children on the same field, keeping the other devices accessible. Three meters
remain available alongside every card in the saved profile, up to51 entries.
The three meter screens retain their horizontal swipes and ring controls.
Opening/returning preserves the overview camera. Hold an empty part of the
overview for more than650ms to return to the previous screen without selecting.
Pressing a bubble reveals its Russian name. After any drag, release cannot open
a device, including a drag that returns to its starting point.

In the overview the ring controls zoom exclusively. Actual WB or media commands
are routed only on their own control screens. Mode is checked again after
processing communications to avoid using a stale input route. A meter opened by
an animation cannot consume the zoom delta a second time. Existing wake filters
remain in place.

## Rendering and resources

`honeycomb_model.h` defines hexagonal rings, radial shrinking/compaction and damped
spring bounds. Inertia uses bounded16ms substeps; transient animations use wall
time. Tiny residual velocities converge to zero. Taps prefer the largest bubble
when projected hit circles overlap. Press feedback and a200ms app-entry expansion
are separate from the saved camera.

The chosen icon is composited last. Its target screen is prepared underneath the
persistent top-layer overview before the frame starts fading, so handoff doesn't
expose an empty screen or dark neighboring circles above the expanding icon.
On return, the overview's fresh frame is completed before unhide. Profile changes
cancel old gesture candidates and clamp the camera to the new field.

The renderer uses one360×360 RGB565 frame and a fixed51-slot pool of96×96 icon
sprites, all in PSRAM. Original vector glyphs are rasterized into their slots only
when profiles/colors change. Bilinear scaling smooths the glyphs at fractional
zoom through fixed-point RGB565 interpolation. Only the union of old/new painted
regions is invalidated, and unchanged opacity isn't written repeatedly.
Culled/off-screen nodes skip pixel work; idle overview frames are not
invalidated. Confirmed off/unavailable lights get dimmed sprites. Russian captions
use the existing Cyrillic-capable font.

The grid is independent of the PC. It enumerates the persisted widget profile
without rewriting it and keeps MQTT polling active in all modes. Relevant already
verified local widget/profile/icon modules were brought into the experimental
branch to preserve direct controls, custom colors and legacy profile serialization.
No profile migration or credential changes are required. Browser preview data is
a credential-free export containing card names, IDs, icons and colors only.

## Checks

`node experiments/electric-meter/honeycomb-model.test.mjs` verifies51 unique
positions, spacing, fit-all projection, edge scaling, hit priority and spring rest.
`node experiments/electric-meter/verify-honeycomb.cjs` exercises the live browser
preview: zoom bounds, pan/return without tap, meter/device opening, camera memory,
and narrow-window layout. The existing meter preview smoke remains available.

`OverviewProbe` performs authenticated tests on the actual knob, including real
profile enumeration, zoom, return drag, meter/direct light opening, MQTT liveness
and a temporary48-card stress profile. The stress profile contains unbound test
cards; no physical channel commands are sent. A finally block restores the exact
original profile and credentials; the protected PC profile is never modified.

## Measured result

Both the actual13-card profile (+3 meters) and the51-entry stress profile passed
authenticated device checks: zoom bounds, fit-all, return-drag suppression, direct
meter/light entry and MQTT liveness. The original profile was restored after each
stress run. Display errors remained0. A separate pixel property check validates
packed RGB565 interpolation against channel-wise reference values on20000 cases.

In the same51-bubble fit-all case the initial floating renderer took161441µs.
The fixed-point version took27894µs with a39906µs display frame stage. The
dirty-region handoff version measured31443µs plus18129µs: combined about49.6ms
versus67.8ms, a theoretical37% throughput increase in that test, not a claim of
measured physical-panel FPS. A packed32-bit sprite experiment increased rendering
time and was removed; final sprites stay RGB565, preserving about940KB PSRAM.

Final firmware0.14.3 uses2211258/3145728 flash and152376/327680 static RAM.
Binary SHA256:D916AC2CDCA94F4093DBEFF4D9948CE61B2F6876B5D545890DAB202F05AF85CC.
Review caught and fixed stale post-communication encoder routing, missing Cyrillic
captions, stale first overview frames, handoff-close ownership and generation
gesture cancellation. Subjective smoothness and the physical panel remain subject
to actual display throughput; the renderer is not a60FPS watchOS compositor.
