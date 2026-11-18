# Honeycomb overview for the round controller

User approved implementation of the previously described Apple Watch style
overview: down swipe opens, crown zooms, finger pans, tap directly opens a device.
Keep all three meter demos. Match the classical free-panning honeycomb rather
than substituting a fixed rectangular list. No claim of pixel-identical watchOS.

Reference research: Apple grid/crown interaction, LVGL's bubble component article,
LVGL_Demos9.3. No drop-in compatible8.4 widget found; implement a native8.4 adapter
with original catalog art, radial edge shrinking/compaction, damped inertia,
spring bounds, press feedback and app-entry zoom.

1. Bring the relevant already verified widget/profile/icon modules from the
   current C:/Waveshare working checkout into this isolated experimental branch.
   Add narrow enumeration/open APIs, no profile or credential migration.
2. Implement honeycomb geometry/input/physics with deterministic tests. Cache
   original vector glyphs in PSRAM and rasterize a single bounded frame, avoiding
   hundreds of LVGL allocations. Support48 profile cards plus3 meter entries.
3. Integrate into both meter and normal widget/media routing. Keep MQTT polling
   alive in every mode, preserve zoom/pan across opening a device, suppress tap
   after any drag or wake contact. Group bubbles focus their devices on the same
   field. Knob zoom never sends device commands.
4. Add a live browser preview using matching geometry and profile-shaped test
   data; exercise pan, zoom bounds, hit priority, return drag, inertia convergence,
   51 entries, direct selection and independent meter state.
5. Build, review, install OTA, verify actual routing/zoom/selection/profile hash,
   MQTT liveness, memory/display errors. Restart Companion with existing flags.
   Document references, measured limits and how to enter/leave the overview.
