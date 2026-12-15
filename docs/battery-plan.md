# Battery / Charging Plan

Status: **Phase 0 image packed** (`build/xnu-recovery-1009-batt.img`, `rubybatt=1`,
sha1 `7230478672f59d518ca53ba93bc9b73e3b693cb7`). Phase 1/2 implementation queued.

## Why the phone shows a fake 100%

The running kernel has **no charger driver at all**. Three battery-related layers
exist but none is active:

1. **SweetBattery** (`iokit/Kernel/arm/SweetBattery.cpp`, ruby series 0062 → 0154 →
   0156b): the `IOPMPowerSource` service `powerd` reads. Without `rubybatt=1` or
   `sweetbattery=1` it publishes the static fallback
   `100% 4200mV external=1 charging=0` — exactly the line every boot log shows.
2. **ruby_battery.c** (ruby 0154, bus-share 0155, HAL-share 0158): MT6360 reader on
   I2C5 via GPIO bit-bang, **read-only**. With `rubybatt=1` SweetBattery polls it
   every 5 s (2 s after state change) and publishes a voltage-derived SOC
   (`mv = ocv_code * 1250 / 1000`, uncalibrated), `external` from 0xE7 bit 4,
   `charging`/`full` from CHG_STAT 0x4A bits[7:6]. **Our boot-args never set
   `rubybatt=1`**, so this path has never run on the A34.
3. **0929 battery code** (`a34_clocks.c`): boot-time MT6359P AUXADC VBAT +
   `CHR_CON0` charger detect + RTC `fg-soc` (Android's last SOC) for the
   `A34 BAT` heartbeat line only. Not connected to SweetBattery.

Nobody ever **writes** to the MT6360 charger. LK configures it before boot
(`lk_charger` DT node) and TWRP/Android drive it with `mt6360_pmu_chg.ko`; iOS
never does. Whether the phone charges under iOS therefore depends entirely on
what LK left programmed — Phase 0 measures that.

## Hardware map (verified)

- **MT6359P** (main PMIC, pwrap @ 0x10026000, I2C3 @ 0x18):
  - AUXADC: `AUXADC_RQST0` 0x1108 / `AUXADC_ADC0` 0x1088 (0929 already reads VBAT).
  - FGADC (fuel-gauge ADC): `FGADC_CUR_CON0` 0xd8a (current, 0.763 mA/count at the
    A34's 5 mΩ sense — `r-fg-value = <0x05>` in the DTS `mtk-gauge` node),
    `FGADC_CAR_CON0/1` 0xd14/0xd16 (coulomb counter, latch via `FGADC_CON1` 0xd0a),
    `FGADC_CON1` 0xd0a. Same gauge architecture HackiOS proved on `redwood_battery.c`
    (`research/metal/prior/hakios-mtk/xnu/files/bsd/dev/`).
  - RTC bank: `RTC_AL_MTH` 0x5aa bits[14:8] = last SOC (Android writes it; 0929 reads).
  - `mt6359p-gauge` DT node; Samsung SIOP gauge at I2C 0x6f
    (`gauge = <0x6f>` in `low-battery-throttling`) — auth protocol not researched;
    the MT6359P FGADC path is the accessible one.
- **MT6360** (charger, **I2C5 @ 0x34**, `i2c5@11d00000`):
  - Two register-address forms for the same registers: 8-bit MFD form
    (`research/battery/mt6360.h`: CHG_CTRL1 0x11 … CHG_STAT 0x4A, USB_STATUS1 0x27,
    CHRDET/FOD_STAT 0xE7, ADC_BAT_DATA_H/L 0x52/0x53) and the vendor charger
    driver's 16-bit extended form (+0x300: 0x311, 0x34A, 0x327, 0x3E7, 0x352 —
    `research/battery/mt6360_pmu_chg.c`). Ruby's bit-bang uses the 8-bit form and
    is proven on an MT6877 board. Verify on first A34 boot (DEV_INFO 0x00, expect
    vendor nibble 0x50 in bits[7:4]).
  - Control: CHG_CTRL1 0x11 bit0 OPA_MODE (charge enable; vendor enable path writes
    0xff — check line ~1547), CHG_CTRL2 0x12 bit0 CHG_EN, TE_EN bit4,
    AICR 0x13[7:2] (50 mA steps, 100 mA–3.25 A), VOREG 0x14[7:1] (10 mV steps,
    3.9–4.71 V), MIVR 0x16[7:1] (100 mV steps, 3.9–13.4 V), ICHG 0x17[7:2]
    (100 mA steps, capped 3 A per ALPS07902899), IEOC 0x19[7:4] (50 mA steps),
    EOC_EN 0x19 bit3 (Samsung).
  - Status: CHG_STAT 0x4A bits[7:6] (1=charging, 2=full — matches ruby),
    VBAT_TRICKLE bit4, VBAT_LVL bit5; USB_STATUS1 0x27[6:4] charger type
    (DCP/CDP/SDP/Apple/Samsung TA enums in the vendor driver); CHG_STAT1 0xE0
    (PWR_RDY/MIVR events); CHRDET_STAT 0xE7.
  - **Own ADC** (the charger die measures the battery): `ADC_BAT_DATA_H/L` 0x52/0x53,
    `ADC_CONFIG` 0x56 (ZCV), `ADC_EN2` 0x57, report regs 0x5A–0x5E; channels
    USBID/VBUSDIV5/VSYS/VBAT/IBUS/IBAT/TEMP_JC/TS (DTS `io-channels` of the `chg`
    node; vendor reads IBAT via IIO at line ~2317, dump loop ~2395).
  - **CHGENB = PIO 27, active-low** — gates charging independently of the registers.
- **A34 DTS tuning** (`recon/android-DYG1/live.dts`, `mt6360@34/chg`):
  ichg 2000 mA (idx 19), aicr 500 mA (idx 8), mivr 4.4 V (idx 5), cv 4.35 V
  (VOREG idx 45), ieoc 150 mA (idx 1), vinovp 14.5 V, safety-timer,
  ircmp-resistor, en-te, en-wdt, aicc-once, post-aicc, bc12-ref.
- Battery: 5000 mAh single cell (SweetBattery nominal 5020).

## Phases

### Phase 0 — `rubybatt=1`, no code (image ready)

`build/xnu-recovery-1009-batt.img` = kernel 1009 + standard args + `rubybatt=1`
(it lands in `/chosen/a34-bootargs`; patch 0990 joins it before parsing). Boots
the existing MT6360 read path: real voltage-derived %, charging/full/external
state from CHG_STAT/0xE7. **Answers empirically whether LK leaves the charger
on** and whether I2C5 bit-bang works on the A34 (failure mode is benign:
`MT6360 read failed; holding last 4200mV` → static fallback).

### Phase 1 — `a34chg=1`: MT6360 charger control (patch 1014)

New `bsd/dev/a34_charger.c` using ruby_hal I2C5 primitives + the 0155 bus lock
(touch is on I2C0 on the A34, so no contention expected; ruby_probe contention is
covered by the lock):

- Boot dump (one-shot, always when enabled): DEV_INFO, CHG_CTRL1–10, USB_STATUS1,
  CHG_STAT, CHRDET_STAT, CHGENB GPIO raw state; cross-check 0xE7 bit4 against
  USB_STATUS/CHG_STAT (ruby's `external` assumption).
- Enable sequence when `a34chg=1`: OPA_MODE/CHG_EN per the vendor driver's enable
  path, program ICHG/AICR/MIVR/VOREG/IEOC from the DTS values above, drive CHGENB
  low, read everything back, log before/after.
- Verify current flows: read IBAT/VBAT via the MT6360 ADC (direct register path;
  exact trigger/scaling from the vendor ADC section + the `adc` node in live.dts).
- Safety discipline (from ruby P2.2): charger registers only — no rails/PMIC
  writes; idempotent; failed reads keep the last valid sample; never publish 0%.
- Heartbeat: extend the `A34 BAT` line (a34_clocks.c / a34_diag.c a34hb mechanism)
  with charger type, CHG_STAT, IBAT, VBAT trend.

### Phase 2 — real SOC + current (patch 1015)

MT6359P FGADC per the HackiOS technique, same 5 mΩ sense:

- Latch/read `FGADC_CUR_CON0` (signed current, mA/count = 6300·R/... verify the
  count→mA scaling from redwood_battery.c: 0.763 mA/count at 5 mΩ).
- Coulomb counter `FGADC_CAR_CON0/1`; calibrate µAh/count empirically
  (HackiOS did; or derive from the ADC full-scale + sense resistor).
- SOC = RTC `fg-soc` start point ± counter delta; fall back to the Phase 0/1
  voltage estimate when the counter is unhealthy.
- Publish real current + SOC through SweetBattery (this touches ruby's
  SweetBattery.cpp — add its baseline state to a34tree first, following the
  `b01d663 baseline SweetFramebuffer.cpp` precedent; the conf entry already
  exists at iokit/conf/files.arm64:27).
- Current sign is the authoritative charging indicator; cross-check CHG_STAT.

### Phase 3 — polish (later)

Temperature (MT6360 TEMP_JC/TS or MT6359P bat-temp channel), TimeRemaining
estimation, learned `AppleRawMaxCapacity` from full-charge events, cycle count
(SIOP gauge if auth is ever cracked), optional SOC write-back to RTC.

## Test plan

1. Flash `xnu-recovery-1009-batt.img` (phone in TWRP → `tools/run-test.sh`).
   Observe: status-bar %, charging icon, `SWEET BATTERY:` log lines; pull the log
   and record VBAT + CHG_STAT over ~10 min plugged in → decides whether LK charges.
2. Phase 1 image (`rubybatt=1 a34chg=1`): IBAT > 0, VBAT rising over 30 min,
   charging icon, no instability (touch is on I2C0 — watch for I2C5 lock issues).
3. Phase 2 image (+ SOC flag): SOC tracks reality vs TWRP/Android readings;
   current flips sign on unplug; heartbeat line shows I/SOC.

## Open questions

- Does LK leave the MT6360 charging at handoff? (Phase 0 answers.)
- CHGENB state/polarity at boot in iOS. (Phase 1 dump answers.)
- MT6360 ADC trigger + scaling for direct register reads. (Vendor driver lines
  ~330–340, ~2200–2450; `adc` node in live.dts.)
- SIOP gauge auth (deferred; FGADC is sufficient).
- Ruby's 0xE7 bit4 = external-power assumption on the A34. (Phase 1 cross-check.)

## References

- `research/battery/mt6360_pmu_chg.c` — vendor charger driver (Fede2782
  android_kernel_samsung_a34x @ sep-16.0/stock): register map, enable path,
  ADC channels, charger-type enums, dump function.
- `research/battery/mt6360.h`, `mt6360-private.h`, `mt6360_charger.c` — MFD side.
- `ref/ruby-ios-bringup/patches/0154,0155,0156b,0158` — ruby battery series
  (MT6360 reader, I2C5 bus lock, SweetBattery refinement, I2C HAL).
- `research/metal/prior/hakios-mtk/xnu/files/bsd/dev/redwood_battery.c`,
  `redwood_mtkbatt.c`, `iokit/Kernel/RedwoodBattery.cpp` — MTK gauge technique
  (FGADC current, RTC SOC, coulomb counter) + the iOS power-source contract.
- `ref/a34-base/xnu/patches/0062-sweet-touch-power-battery.patch` — original
  SweetBattery + IOPMPowerSource contract (powerd reads
  `IOPMPowerSource` "InternalBattery-0").
- `recon/android-DYG1/live.dts` — A34 charger/gauge/RTC DT nodes + tuning values.