# Widget Platform Implementation Plan

> Use independent file ownership for Core, firmware and PC implementation, then one integrated review. Do not commit or push implementation without an applicable user request; baseline commit/push is already complete.

**Goal:** Room profile editor, hierarchical launcher and startup cards, with standalone WB MQTT light/climate controls.

**Architecture:** Bounded validated JSON profile persisted on PC (DPAPI) and ESP32 (NVS blob); chunked authenticated transfer; reusable LVGL views and background MQTT provider. Existing media pipeline stays intact.

**Tech Stack:** .NET 10, C#, React/shadcn, Arduino ESP32/LVGL 8, MQTT 3.1.1.

**Spec:** docs/widget-platform-spec.md

- [x] Core: WidgetProfile/WidgetCard/BrokerConfiguration validation and serialization; profile_ack parsing and secret-safe envelope. Meaningful validation/transport tests.
- [x] Firmware: profile receiver and atomic persistence, launcher/group navigation, startup restore, reusable direct-control UI, nonblocking MQTT provider; compile and diagnostics. Only firmware files.
- [x] PC: DPAPI per-device profile store, profile sender/ACK lifecycle, dashboard commands/state, shadcn editor with broker masked secret and start-card picker. Browser and backend tests.
- [x] Integration: disposable MQTT broker, real device OTA + profile/persistence/MQTT probes, normal media regression, review and final service restart.

Review focus: malformed/cyclic/oversized profiles preserve previous config; credentials never reach state/logs/Git; broker outages do not freeze UI; a reconnect reuses acknowledged profile without resetting navigation; independent profiles do not silently overwrite other device configuration.
