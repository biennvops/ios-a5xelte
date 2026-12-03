# hero2lte Disabled Agents & Daemons Bringup Plan

Status baseline recorded from repository inspection (`xnu/patches/`, `tools/`, `gpu/`, `backup/hero2lte/boot-stock.img` DTB #8 for `hw_rev=8`) and live device observation over SSH (`192.168.7.2`, iOS 16.7.16 `D22AP`, kernel `0400`).

---

## 1. Current Inventory of Disabled, Blocked, or Degraded Jobs

Agents, daemons, extensions, and plug-ins on `hero2lte` are currently suppressed across five mechanisms:

1. **Kernel `heronoexec` boot-arg (`bsd/dev/herolte_gl.c:herolte_noexec()`, returns `EPERM`):**
   - `searchd`, `ReportCrash`, `aggregated`, `analyticsd`, `cloudd`, `homed`.
   - CPU-capped via `herocap` / `herowidgetcap`: `coreduetd:15`, `chronod:15`, `dasd:15`, `mobileassetd:15`, `trustd:20`, `NewsToday2:15`, WidgetKit extensions (`10%`), plus `PRIO_DARWIN_BG` in `gpu/eagl/test/hero-run.c` (`widgets_to_background()`).
2. **Kernel hardcoded `herolte_noexec()` (`0307`, `0325`):**
   - `AegirPoster` (Metal 3D watch/earth poster), `SiriTTSSynthesizerAU`, `KonaSynthesizer`, `MacinTalkAUSP`.
   - `xpcproxy` still churns (`2–7%` CPU in `TOP 5s`) when clients/LaunchServices retry blocked jobs.
3. **`/private/var/db/com.apple.xpc.launchd/disabled.plist` (rewritten at boot by `hero-run.c:disable_refused_jobs()`):**
   - **Hardcoded 8 in `hero-run.c`:** `com.apple.bluetoothd` *(bypassed in `/System/Library/xpc/launchd.plist` via `com.apple.bluetoothd.herolte`)*, `com.apple.voicemail.vmd`, plus the 6 `heronoexec` jobs.
   - **25 in `tools/herolte-disabled.list` (`/private/var/herolte/disabled.list`):** `fairplayd.H2`, `healthd`, `remindd`, `email.maild`, `siriinferenced`, `siriknowledged`, `siriactionsd`, `assistantd`, `financed`, `fitcore`, `fitnesscoachingd`, `triald`, `mediaanalysisd`, `itunescloudd`, `Maps.mapspushd`, `navd`, `ap.adprivacyd`, `ap.promotedcontentd`, `amsengagementd`, `watchlistd`, `wifip2pd`, `coreduetd`, `SiriTTSService.TrialProxy` *(actually running as PID 483 because framework `.xpc` bundles are not gated by `launchd` `disabled.plist`)*, `sirittsd`, `dasd`.
   - **5 stock/Watch entries present on live device:** `bootpd`, `dhcp6d`, `magicswitchd.companion`, `relevanced`, `security.otpaird` (plus 22 stock-disabled `NanoLaunchDaemons*`).
4. **Removed from `/System/Library/xpc/launchd.plist` (`tools/herolte-tune-ios-root.sh`, plists remain in `/System/Library/LaunchDaemons/`):**
   - `com.apple.CommCenter.plist` (`_LimitLoadToDeviceTree=baseband`), `com.apple.CommCenter-noncellular.plist` (`_LimitLoadFromDeviceTree=baseband`), `com.apple.CommCenterMobileHelper.plist`, `com.apple.CommCenterRootHelper.plist`.
5. **Moved HAL Plug-Ins / ADT-Gated / Missing-Hardware Services:**
   - Moved aside by `hero-run.c`: `/System/Library/Audio/Plug-Ins/HAL.disabled/BTAudioHALPlugin.driver`.
   - Skipped by ADT/Hardware limits or missing drivers: `biometrickitd.pearl` (`pearl-sep`), `SepUpdateTimer` (`hilo`), `iomfb_bics_daemon` (`hilo`/`twodbl`), `anomalydetectiond` (`targettype`), `driverkitd` (no dexts), `applecamerad` (camera runs via `/dev/hakios-camera` + `libnotefecam.dylib`), `gpsd`, `sensorkitd`, `SensorKitALSHelper`, `relatived`, `arkitd`, `motiontrackingd`.
   - Running but degraded without hardware/service backends: `thermalmonitord` (`<Error> no HID services`), `wifid` (`Failed to set locale`), `nfcd`/`seld`/`seserviced` (no NFC/eSE driver), `SpringBoard` (`CTServerConnection` errors without `CommCenter`), `duetexpertd`/`chronod`/`useractivityd`/`parsecd`/`assetsd` (`XPC connection invalidated` against disabled daemons).

---

## 2. Phase 0: Bringup Tooling & Launchd Hygiene (Prerequisite)

Before enabling individual compartments:

- **Single source of truth for `disabled.plist`:** Remove the hardcoded `jobs[]` list in `gpu/eagl/test/hero-run.c` (`disable_refused_jobs()`) so `tools/herolte-disabled.list` (`/private/var/herolte/disabled.list`) is authoritative, and preserve stock/Nano entries already in `/private/var/db/com.apple.xpc.launchd/disabled.plist` when updating rather than truncating blindly.
- **Drop-zone toggle for Bluetooth audio:** Gate `disable_bluetooth_audio()` in `hero-run.c` behind `!access(DROP_DIR "btaudio.on", F_OK)` (or reversible restore) so `BTAudioHALPlugin.driver` can be toggled cleanly without recompiling `autorun`.
- **Snapshot `/System/Library/xpc/launchd.plist`:** Keep an untouched backup on device (e.g. `/private/var/herolte/launchd.plist.orig`) before modifying any job entries.
- **Measurement gate per compartment:** After every enablement, verify over SSH + kernel log (`herodiag` / `hero-oslog` / `ps aux`) that:
  1. `xpcproxy` does not enter a crash/respawn loop.
  2. Idle CPU (`TOP 5s`), `HEROLTE C2` screen-off residency (`>90%`), and SoC temperature remain within baseline.

---

## 3. Compartmentalized Feature Bringup Plan

### Compartment 1 — Diagnostics, Crash Reporting & Telemetry
- **Jobs:** `com.apple.ReportCrash`, `com.apple.analyticsd`, `com.apple.aggregated`.
- **Hardware/Software feature:** Local crash dump collection (`/private/var/logs/CrashReporter/`), CoreAnalytics XPC sink (`osanalyticshelper`, `parsecd`), power/battery aggregation (`SweetBattery`, `TMU` `0x10060000..c000`).
- **Bringup steps:**
  1. Remove `ReportCrash` from `heronoexec` (`BOOT` cmdline) and `disabled.list` first so any crashes in later compartments produce real backtraces.
  2. Remove `analyticsd` from `heronoexec` and `disabled.list`; verify `CoreAnalyticsMessenger` matching and `osanalyticshelper` CPU.
  3. Remove `aggregated` from `heronoexec` and `disabled.list` (start with `herocap=aggregated:15`); check powerlog overhead and whether TMU thermal `IOHIDEventService` stubs are needed alongside `thermalmonitord`.

### Compartment 2 — Bluetooth Audio
- **Jobs / Plug-in:** `/System/Library/Audio/Plug-Ins/HAL/BTAudioHALPlugin.driver`, `com.apple.BTServer.avrcp`, `com.apple.BTServer.le`, `com.apple.BTServer.map`, `com.apple.BTServer.pbap`.
- **Hardware mapping:** Broadcom `BCM4359C0` on UART1 (`0x14c20000`, `bt-murata.hcd`); `bluetoothd`, `BlueTool`, `bluetoothuserd`, `cloudpaird` are already active (`kern.notefe_bt=8`).
- **Status (`xnu 0401`):** **Done for A2DP & AVRCP Absolute Volume** (`BTAudioHALPlugin.driver` restored via `btaudio.on`, `sweet_amfi.c` entitlement-backed `PRIV_SKYWALK_*` unblocks `com.apple.bluetooth.Pipe`/`AudioPipe` with `priv_check=1`, UART1 upgraded to `3,000,000` baud in `herolte_gl.c`). Verified smooth Safari A2DP playback + volume control on `WH-CH520` (`0` lost/resyncs, `0` `Audio Queue full`). Remaining optional scope: HFP SCO voice routing (`0x03` SCO over UART1 vs PCM to `cs47l91`) once mic input is up.

### Compartment 3 — Haptics & Microphone / Audio Input
- **Jobs / Plug-in:** `HakiosAudio.driver` (`Actuator` + `Codec`), `com.apple.corespeechd`, `com.apple.voiced`.
- **Hardware mapping (DTB #8):**
  - Haptics: `max77854` haptic block (`0x66` @ `0x13650000`) + `pwm@136c0000` -> `/dev/hakios-haptic` (kernel buzz already works).
  - Audio Codec & Mic: Cirrus Logic `cs47l91` (`spi@14d20000`) + `max98506` (`0x13640000`) + `I2S0` (`0x11440000`) -> `/dev/hakios-mic` (`imic`).
- **Status (`xnu 0402`):** **Done for both Haptics & Microphone.**
  1. **Haptics (`Actuator`):** `CoreHaptics` + `AudioServicesPlaySystemSound(4095)` verified physically on `/dev/hakios-haptic`.
  2. **Microphone (`Codec` -> `/dev/hakios-mic`):** `xnu/patches/0402-herolte-mic-hakios.patch` brings up `cs47l91` (`IN1R` DMIC, `MICVDD 0x0200`, `MICBIAS2/2A`, `LHPF1`, `AIF1TX1/2`) + `I2S0` simultaneous TX+RX (`I2SMOD` `TXR=2<<9`) paced at `48,000 Hz` from the shared `26 MHz` clock (`0` lost, `0` full). Verified live via raw 1 kHz speaker->mic loopback (`47.8 kHz`, `998 Hz` peak), `AVAudioEngine` (`Record-only` & `PlayAndRecord`, `48000 Hz 1ch`), and `AVAudioRecorder` `.m4a` AAC capture (`988 Hz` decoded). Remaining optional follow-up: `voiced` / `corespeechd` testing.

### Compartment 4 — Background Scheduling, Context & Spotlight
- **Jobs:** `com.apple.coreduetd`, `com.apple.dasd`, `com.apple.searchd`.
- **Hardware/Software feature:** Pure iOS software stack (Duet activity budget, context store, Spotlight index on HFSX UFS). Currently causes `duetexpertd`, `chronod`, `useractivityd`, `assetsd` XPC invalidation churn.
- **Bringup steps:**
  1. Re-enable `coreduetd` (keep `herocap=coreduetd:15` + `PRIO_DARWIN_BG`) and inspect `hero-oslog` for why it looped at ~30% idle in `0389`.
  2. Re-enable `dasd` (with `herocap=dasd:15` + `PRIO_DARWIN_BG`) and confirm screen-off `C2` residency remains `>90%`.
  3. Remove `searchd` from `heronoexec` and `disabled.list`; allow Spotlight indexing to finish and confirm steady-state idle.

### Compartment 5 — Wi-Fi P2P / AWDL / AirDrop
- **Jobs:** `com.apple.wifip2pd`.
- **Hardware mapping:** `BCM4359C0` PCIe (`0x157a0000`, `herolte_wifi.c`, `sweet_apple80211.c`, `sweet_net.c`).
- **Bringup steps:**
  1. Verify Samsung `bcmdhd_sta.bin_c0_plus_blob` firmware P2P/AWDL support (`bsscfgidx`, P2P-GO/GC).
  2. Implement `p2p0`/`awdl0` virtual interface and missing `Apple80211` AWDL/P2P requests in `herolte_wifi.c` / `sweet_apple80211.c`.
  3. Re-enable `com.apple.wifip2pd` and test AirDrop / AirPlay P2P discovery with `sharingd`.

### Compartment 6 — GNSS, Sensor Hub & Thermal HID
- **Jobs:** `com.apple.gpsd`, `com.apple.locationd`, `com.apple.sensorkitd`, `com.apple.SensorKitALSHelper`, `com.apple.relatived`, `com.apple.arkitd`, `com.apple.accessibility.motiontrackingd`, `com.apple.healthd`, `com.apple.fitnesscoachingd`, `com.apple.navd`, `com.apple.Maps.mapspushd` (deferring `com.apple.fitcore` if Watch/DRM-blocked).
- **Hardware mapping (DTB #8):**
  - Broadcom `BCM4773` combo GNSS + SSP Sensor Hub on `spi@14d30000` (`/gps` `bcm4753`, `ssp,BCM4773`, `ssp-host-req`, `ssp-mcu-req`, `ssp-mcu-resp`) covering accel, gyro, mag, barometer, ALS, proximity, pedometer.
  - Board sensors: `sx9310` grip (`0x14E60000`), `max86900` HRM (`0x13670000`), `/hall` cover GPIOs, `TMU` (`0x10060000..c000`).
- **Bringup steps:**
  1. Bring up `spi@14d30000` (`BCM4773` firmware load + SSP packet decoder) and publish `IOHIDEventService` sensor nubs (IMU/ALS/Prox) plus TMU thermal HID services (eliminates `thermalmonitord` `<Error> no HID services`).
  2. Expose `BCM4773` GNSS stream to `gpsd`/`locationd`, then enable `navd` + `Maps.mapspushd`.
  3. Enable `sensorkitd`, `SensorKitALSHelper`, `relatived`, `motiontrackingd`, `arkitd`, then `healthd` + `fitnesscoachingd`.

### Compartment 7 — Telephony Stack (Non-Cellular First, Baseband Optional)
- **Jobs:** `com.apple.CommCenter-noncellular` (vs `com.apple.CommCenter`), `com.apple.CommCenterMobileHelper`, `com.apple.CommCenterRootHelper`, `com.apple.voicemail.vmd`.
- **Hardware mapping (DTB #8):** Exynos **Shannon 335** modem (`shmem@F0000000` + `mcu_ipc@10540000`), **not** an Apple ARI/QMI baseband.
- **Bringup steps:**
  - **Track A (Non-cellular CoreTelephony — recommended first):** Restore `com.apple.CommCenter-noncellular.plist` (plus `CommCenterMobileHelper`/`CommCenterRootHelper` if required) in `/System/Library/xpc/launchd.plist` with no `baseband` ADT node. Use `ReportCrash` + `hero-oslog` to fix its startup failure on `D22AP` so `CTServerConnection` serves `SpringBoard` cleanly without `herosb.c`'s `resetIdleTimerForReason:` filter. Keep `voicemail.vmd` disabled.
  - **Track B (Cellular baseband — long-term):** Implement Shannon IPC (`shmem@F0000000`) <-> Apple Baseband ARI/QMI bridge + `baseband` ADT node + `CommCenter.plist` + `abm-helper`/`DumpBasebandCrash` + audio voice path.

### Compartment 8 — NFC & Secure Element
- **Jobs:** `com.apple.nfcd`, `com.apple.seld`, `com.apple.seserviced`, `com.apple.financed`.
- **Hardware mapping (DTB #8):** Samsung `sec-nfc@27` (`HSI2C 0x13670000`) + `ese_spi@0` (`0x14d50000`, `ese_p3`).
- **Bringup steps:**
  1. `nfcd`/`seld`/`seserviced` already spawn; implement `sec-nfc@27` I2C/NCI kernel driver for `nfcd` (`CoreNFC` tag reading).
  2. Keep Apple Pay SE provisioning (`seld`/`seserviced`/`financed`) separate unless non-Apple SE applets are explicitly emulated (Samsung `ese_p3` lacks Apple Stockholm keys).

### Compartment 9 — Siri, Voice Shortcuts & Text-to-Speech
- **Jobs:** `com.apple.sirittsd`, `com.apple.SiriTTSService.TrialProxy`, `SiriTTSSynthesizerAU`, `KonaSynthesizer`, `MacinTalkAUSP`, `com.apple.siriactionsd`, `com.apple.siriknowledged`, `com.apple.siriinferenced`, `com.apple.assistantd`.
- **Hardware/Software dependencies:** Speaker output (working), Sandbox container paths (`0342`, added *after* `0325` disabled TTS AudioUnits), `triald` (Compartment 10), Mic input (Compartment 3 for `assistantd`).
- **Bringup steps:**
  1. Remove the 3 TTS AudioUnits from `herolte_noexec()` (`0325`) and re-enable `sirittsd` / `SiriTTSService.TrialProxy`; test `AVSpeechSynthesizer` now that `0342` sandbox extensions exist.
  2. Enable `triald` -> `siriactionsd` -> `siriknowledged` -> `siriinferenced` -> `assistantd` (after `/dev/hakios-mic` works).

### Compartment 10 — Cloud, Productivity, Media & Store Daemons
- **Jobs:** `com.apple.remindd`, `com.apple.email.maild`, `com.apple.triald`, `com.apple.mediaanalysisd`, `com.apple.cloudd`, `com.apple.homed`, `com.apple.itunescloudd`, `com.apple.amsengagementd`, `com.apple.watchlistd`, `com.apple.ap.adprivacyd`, `com.apple.ap.promotedcontentd`.
- **Hardware/Software mapping:** Pure software/network/keychain (`SweetKeyStore` wrap/unwrap, `en0` Wi-Fi, `0342` Sandbox), plus Exynos `mfc0@152E0000` hardware video decode to offload `mediaanalysisd`.
- **Bringup steps:**
  1. `remindd`, `email.maild` (local Reminders & Mail sync).
  2. `triald` (ML/asset updates, capped if noisy), `mediaanalysisd` (capped via `herocap` + `PRIO_DARWIN_BG`; pair with MFC hardware decode).
  3. `cloudd`, `homed` (remove from `heronoexec` & `disabled.list`; verify iCloud/HomeKit with `SweetKeyStore`).
  4. `itunescloudd`, `amsengagementd`, `watchlistd`; keep `adprivacyd`/`promotedcontentd` disabled unless ad-attribution testing is needed.

### Compartment 11 — Hardware-Blocked / Non-Applicable Boundaries
- **`AegirPoster`:** Requires **Metal** (`0307`); remove from PlugInKit/PosterBoard registration rather than `EPERM`-failing in `xpcproxy`, or defer until a Metal-on-GLES layer exists.
- **`fairplayd.H2`:** Requires Apple SoC FairPlay hardware keys; keep disabled.
- **`biometrickitd.pearl` (`pearl-sep`) vs `vfsspi` Touch ID:** `D22AP` lacks Face ID IR hardware; `hero2lte` has Synaptics `vfs7xxx` (`spi@14d70000`), which would require Touch ID (`mesa-sep`) + Secure Enclave emulation.
- **Apple-only / Watch / Stock-disabled (`SepUpdateTimer`, `iomfb_bics_daemon`, `anomalydetectiond`, `iap2d`, `driverkitd`, `bootpd`, `dhcp6d`, `sntpd`, `syslogd`, `datastored`, `facemetricsd`, `NanoLaunchDaemons*`):** Missing Apple hardware (`hilo`, `twodbl`, MFi auth) or unused Watch/system services.

---

## 4. Execution Order

1. **Phase 0:** Unify `hero-run.c` + `disabled.list` + snapshot `launchd.plist`
2. **Compartment 1:** `ReportCrash` -> `analyticsd` -> `aggregated`
3. **Compartment 2 & 3 (Haptics):** `BTAudioHALPlugin.driver` + `Actuator` diagnosis
4. **Compartment 9 (TTS) & Compartment 4:** `sirittsd`/TTS AUs & `coreduetd` -> `dasd` -> `searchd`
5. **Compartment 7 Track A:** `CommCenter-noncellular`
6. **Hardware driver compartments:** `3 (Mic cs47l91/I2S0)` -> `6 (BCM4773 GNSS/Sensor Hub + TMU HID)` -> `5 (wifip2pd)` -> `8 (sec-nfc)` -> `10 (Cloud/Media/Productivity)`
