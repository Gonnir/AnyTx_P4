#pragma once
#include <new>
#include "config.h"
#include "storage.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Global settings
//
//  Stored as /settings.bin in LittleFS, which survives reflashing the firmware.
//  (The RP2040 version also had an EEPROM fallback/migration path; a new
//  platform has nothing to migrate, so it is gone.)
//
//  Loading is version-tolerant: see the note in storage.h. Append new fields to
//  AppConfig and existing settings keep working across firmware updates.
// ═══════════════════════════════════════════════════════════════════════════════

class ConfigManager {
public:
    AppConfig cfg;

    void begin() {
        _fs = fsMount();

        if (_fs && fsLoadRecord(FS_SETTINGS, cfg, (uint32_t)CONFIG_MAGIC)) {
            sanitise();
            return;                       // loaded from the filesystem
        }

        setDefaults(DeviceMode::USB_INPUT);
        save();
    }

    bool usingFilesystem() const { return _fs; }

    // Immediate write. Use when the value must survive right now, e.g. just
    // before a reboot.
    bool save() {
        cfg.magic   = CONFIG_MAGIC;
        cfg.version = CONFIG_VERSION;
        _dirty = false;

        hal_fs_save_wait();                        // an older background write should not overwrite it afterwards
        return _fs && fsSaveRecord(FS_SETTINGS, FS_SETTINGS_T, cfg);
    }

    // Preferred for menu edits. Holding left or right would otherwise rewrite
    // flash on every step; the change is kept in RAM and written once the user
    // stops adjusting.
    void markDirty() { _dirty = true; _dirty_at = millis(); }

    // Call once per loop from Core0.
    bool maybeCommit(uint32_t settle_ms = 600) {
        if (!_dirty) return false;
        if (millis() - _dirty_at < settle_ms) return false;
        cfg.magic = CONFIG_MAGIC; cfg.version = CONFIG_VERSION;
        int r = _fs ? hal_fs_save_async(FS_SETTINGS, FS_SETTINGS_T, &cfg, sizeof cfg) : -1;
        if (r < 0) return save();
        if (r == 0) return false;                  // the previous one is still being written: the change is kept, the next round tries again
        _dirty = false;
        return true;
    }

    bool pendingSave() const { return _dirty; }

    // Factory defaults. Every mode gets a sane 1:1 axis mapping, because all
    // input sources expose the same generic axis/button model.
    void setDefaults(DeviceMode m) {
        cfg.~AppConfig(); new (&cfg) AppConfig();   // in place: a temporary copy would take 4 KB of the engine task's stack
        cfg.magic   = CONFIG_MAGIC;
        cfg.version = CONFIG_VERSION;
        cfg.mode    = m;
        modelDefaults(cfg.md, cfg, false);
    }

private:
    bool     _fs       = false;
    bool     _dirty    = false;
    uint32_t _dirty_at = 0;

    // A file written by different firmware may hold values this build cannot
    // use. Clamp anything that would otherwise misbehave.
public:
    // Setting of one panel pin: axis only on an analog pin, the calibration is 0..4095 and ordered.
    static void sanitisePin(PanelPinCfg& p, uint8_t slot) {
        if ((uint8_t)p.func > (uint8_t)PanelFunc::AXIS) p.func = PanelFunc::OFF;
        if (p.func == PanelFunc::AXIS && !panelPinAnalog(slot)) p.func = PanelFunc::OFF;
        if (p.func == PanelFunc::BUTTON && !panelSlotCanButton(slot)) p.func = PanelFunc::OFF;
        if (p.deadband > 25) p.deadband = 0;
        if (p.min < 0 || p.max > panelRawMax(slot) || p.min >= p.max || p.center <= p.min || p.center >= p.max) panelDefaultCal(p, slot);
    }
private:
    void sanitise() {
        normConfigBools(cfg);                     // first: the further checks then see valid bools
        if ((uint8_t)cfg.mode >= (uint8_t)DeviceMode::_COUNT)
            cfg.mode = DeviceMode::USB_INPUT;
        if (cfg.thr_ch >= CRSF_NUM_CHANNELS) cfg.thr_ch = 2;
        if (cfg.ppm.channels < 2 || cfg.ppm.channels > PPM_OUT_MAX_CH)
            cfg.ppm.channels = 8;
        if (cfg.ppm.frame_us < 5000 || cfg.ppm.frame_us > 40000)
            cfg.ppm.frame_us = 22500;
        if (cfg.ppm.pulse_us < 100 || cfg.ppm.pulse_us > 1000)
            cfg.ppm.pulse_us = 300;
        if (cfg.loss_grace_ms > 5000) cfg.loss_grace_ms = 1000;
        // setGlobal() checks these too: one bad value in an old file would make it refuse every change of the global settings.
        if ((uint8_t)cfg.loss_action > (uint8_t)LinkLossAction::CUT_TX) cfg.loss_action = LinkLossAction::CUT_TX;
        if (cfg.inactivity.minutes < 1 || cfg.inactivity.minutes > 99) cfg.inactivity.minutes = InactivityConfig{}.minutes;
        for (uint8_t i = 0; i < MAX_INPUT_AXES; i++)
            if (cfg.rd.cal[i].deadband > 25) cfg.rd.cal[i].deadband = 0;

        for (uint8_t i = 0; i < PANEL_SLOTS; i++) sanitisePin(panelSlotCfg(cfg, i), i);
        if ((uint8_t)cfg.out_mode > (uint8_t)OutputMode::USB_JOY) cfg.out_mode = OutputMode::CRSF;   // the old Bluetooth (3) too
        if (cfg.md.profile_out > 3) cfg.md.profile_out = 0;   // the old Bluetooth (4): the device default

        // hid_port out of range would match no interface at all, so no
        // controller would ever be adopted - a silent total failure.
        if (cfg.hid_port > 1) cfg.hid_port = 0;
        if (cfg.usb_port > 1) cfg.usb_port = 0;

        // The contents of the model and the radio are checked by normModelData / normRadioData (normConfigBools).
    }
};
