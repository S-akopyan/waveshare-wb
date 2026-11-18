# Labeled device islands and enlarged-sprite caching

User accepted grouped spatial islands: no folder bubbles, direct leaf opening,
subtle group headers, header tap focuses the group, overview initially fits all.
Keep saved profile/bindings, three meters and the existing handoff/input safety.

1. Add deterministic shelf packing for variable-size compact honeycomb islands.
   Group leaves by nearest parent; use named buckets for root media/devices and
   meters. Empty groups have no bubble. Resolve nested group titles from profile.
2. Project readable Cyrillic group headers above their members. Fade on zoom,
   avoid header overlap, hit-test visible headers independently of device taps.
   Preserve camera across entry/return and cancel gestures on profile changes.
3. Add a fixed24-slot PSRAM LRU for exact-size enlarged sprites. Invalidate on
   icon/color/profile changes. Use transparent row spans for fast blits while
   keeping interpolation/fade fallback during opening and press feedback.
4. Mirror layout and interaction in preview; test island separation, membership,
   nested/root groups, worst-case27 groups, title focus, direct leaves, warmed
   cache behavior and original meter/gesture regressions.
5. Build, review, OTA and measure cold/warm near-zoom rendering. Check profile
   restoration, MQTT, display errors, bounded memory and restart Companion.
