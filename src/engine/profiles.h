#pragma once
#include <stddef.h>
#include "config.h"
#include "storage.h"

// ═══════════════════════════════════════════════════════════════════════════════
//  Per-device profile storage (LittleFS on the ESP32-P4's flash, see storage.h)
//
//  Every USB controller is identified by its VID/PID and gets its own channel
//  mix, saved as /p/VVVVPPPP.  Plug the device back in and its mapping is
//  restored automatically. On top of that, Menu > Profiles > "Save as new
//  slot" saves a named, hand-managed profile that isn't tied to any device
//  at all - so more than one profile can exist for the same USB controller,
//  or for a mode with no USB device to key on in the first place (SBUS,
//  PPM, ELRS Repeater, Pot/Btn UART). See SLOT_PROFILE_VID below.
//
//  REQUIRES the LittleFS partition from partitions.csv. If it cannot be
//  mounted, available() returns false and the UI says so rather than
//  silently losing profiles.
// ═══════════════════════════════════════════════════════════════════════════════

#define PROFILE_DIR      FS_PROFILE_DIR
#define MAX_PROFILES     16

// A "named slot" profile isn't tied to any physical USB device - it's saved
// and loaded by hand from Menu > Profiles > Save as new slot, so more than
// one profile can exist for the same input mode (or for a mode that has no
// USB device to key on at all, like SBUS/PPM/Pot-Btn UART). It's stored
// exactly like a real device's profile, just addressed with this reserved
// vid (outside any real USB vendor's range) and the slot number as the pid.
#define SLOT_PROFILE_VID 0xFFF0

struct ProfileInfo {
    uint16_t vid, pid;
    char     name[PROFILE_NAME_LEN];
    uint8_t  out_sel = 0;       // a profil kimenete (0 = készülék-alap)
};

class ProfileStore {
public:
    bool begin() {
        _ok = fsMount();
        return _ok;
    }

    bool available() const { return _ok; }

    // ── Load a device's channel mix ─────────────────────────────────────────
    // name_out/name_out_sz are optional: pass a buffer to also get the
    // profile's own saved name back, e.g. to show "which model" is now
    // active (see UIEngine::setModelName()).
    bool load(uint16_t vid, uint16_t pid, ChannelConfig* out, AxisCal* cal, uint8_t* model_id = nullptr,
              char* name_out = nullptr, size_t name_out_sz = 0, SpecialFunction* sf = nullptr,
              TimerDef* timers = nullptr, bool* timer_minute_call = nullptr,
              uint16_t* trim_sound_off = nullptr, bool* panel_io_on = nullptr, uint8_t* out_sel = nullptr,
              ChannelRate2* rate2 = nullptr, ChannelOut* chout = nullptr, WireTAlarm* talarm = nullptr, WireLogic* ls = nullptr, WireMixLine* mixl = nullptr) {
        if (!_ok) return false;
        char path[24];
        makePath(path, sizeof(path), vid, pid);

        // Read whatever the file holds, up to what this firmware expects.
        // Fields added since the file was written keep their defaults, so a
        // profile saved by older firmware still loads. See storage.h.
        DeviceProfile p{};
        long got = fsReadFile(path, &p, sizeof(p));
        if (got < (long)sizeof(uint32_t) || p.magic != PROFILE_MAGIC) return false;
        size_t n = (size_t)got;
        // a fájlból jött bool-ok: csak 0/1 maradhat (lásd normBool a config.h-ban)
        normChannelBools(p.channels, CRSF_NUM_CHANNELS); normSfBools(p.sf, MAX_SPECIAL_FUNCS); normTimerBools(p.timers, MAX_TIMERS);
        normBoolArr(p.timer_minute_call, MAX_TIMERS); normBool(p.panel_io_on); normRate2Bools(p.rate2, CRSF_NUM_CHANNELS);

        memcpy(out, p.channels, sizeof(p.channels));
        if (cal) memcpy(cal, p.cal, sizeof(p.cal));
        if (model_id) *model_id = p.model_id;
        // Profiles saved before special functions travelled with them are
        // shorter than the current struct - leave the live ones untouched
        // rather than wiping them with empty defaults.
        if (sf && n >= offsetof(DeviceProfile, sf) + sizeof(p.sf)) memcpy(sf, p.sf, sizeof(p.sf));
        if (trim_sound_off && n >= offsetof(DeviceProfile, trim_sound_off) + sizeof(p.trim_sound_off))
            *trim_sound_off = p.trim_sound_off;
        // Same for timers (added after special functions).
        if (timers && n >= offsetof(DeviceProfile, timer_minute_call) + sizeof(p.timer_minute_call)) {
            memcpy(timers, p.timers, sizeof(p.timers));
            if (timer_minute_call) memcpy(timer_minute_call, p.timer_minute_call, sizeof(p.timer_minute_call));
        }
        // A panel I/O kapcsolója: a régebbi (rövidebb) profilban nincs benne -> kikapcsolva.
        if (panel_io_on) *panel_io_on = (n >= offsetof(DeviceProfile, panel_io_on) + sizeof(p.panel_io_on)) && p.panel_io_on;
        // A profil kimenete: régebbi profilban nincs -> a készülék alapértéke.
        if (out_sel) *out_sel = (n >= offsetof(DeviceProfile, out_sel) + sizeof(p.out_sel) && p.out_sel <= 3) ? p.out_sel : 0;
        // Dual rate: a régebbi profilban nincs -> minden csatornán kikapcsolva (az alapérték), hiszen a csatornák is lecserélődtek.
        if (rate2) {
            if (n >= offsetof(DeviceProfile, rate2) + sizeof(p.rate2)) memcpy(rate2, p.rate2, sizeof(p.rate2));
            else for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) rate2[i] = ChannelRate2{};
        }
        if (chout) {                                    // szervó-végkitérések: régi profilnál az alapértékek
            if (n >= offsetof(DeviceProfile, chout) + sizeof(p.chout)) { memcpy(chout, p.chout, sizeof(p.chout)); sanitizeChOut(chout, CRSF_NUM_CHANNELS); }
            else for (uint8_t i = 0; i < CRSF_NUM_CHANNELS; i++) chout[i] = ChannelOut{};
        }
        if (talarm) {                                   // telemetria-riasztások: régi profilnál nincs
            if (n >= offsetof(DeviceProfile, talarm) + sizeof(p.talarm)) memcpy(talarm, p.talarm, sizeof(p.talarm));
            else memset(talarm, 0, sizeof(p.talarm));
            for (uint8_t i = 0; i < TELEM_MAX_ALARMS; i++) if (!talarm_valid(talarm[i])) talarm[i] = WireTAlarm{};
        }
        if (ls) {                                       // logikai kapcsolók: régi profilnál nincs
            if (n >= offsetof(DeviceProfile, ls) + sizeof(p.ls)) memcpy(ls, p.ls, sizeof(p.ls));
            else memset(ls, 0, sizeof(p.ls));
            for (uint8_t i = 0; i < LS_MAX; i++) if (!ls_valid(ls[i])) ls[i] = WireLogic{};
        }
        if (mixl) {                                     // keverősorok: régi profilnál nincs
            if (n >= offsetof(DeviceProfile, mixl) + sizeof(p.mixl)) memcpy(mixl, p.mixl, sizeof(p.mixl));
            else memset(mixl, 0, sizeof(p.mixl));
            for (uint8_t i = 0; i < MIXL_MAX; i++) if (!mixl_valid(mixl[i])) mixl[i] = WireMixLine{};
        }
        if (name_out && name_out_sz) {
            strncpy(name_out, p.name, name_out_sz - 1);
            name_out[name_out_sz - 1] = 0;
        }
        return true;
    }

    // ── Save / overwrite ────────────────────────────────────────────────────
    bool save(uint16_t vid, uint16_t pid, const char* name,
              const ChannelConfig* channels, const AxisCal* cal, uint8_t model_id = 0,
              const SpecialFunction* sf = nullptr, const TimerDef* timers = nullptr,
              const bool* timer_minute_call = nullptr, uint16_t trim_sound_off = 0, bool panel_io_on = false, uint8_t out_sel = 0,
              const ChannelRate2* rate2 = nullptr, const ChannelOut* chout = nullptr, const WireTAlarm* talarm = nullptr, const WireLogic* ls = nullptr, const WireMixLine* mixl = nullptr) {
        if (!_ok) return false;

        DeviceProfile p = {};
        p.magic = PROFILE_MAGIC;
        p.vid   = vid;
        p.pid   = pid;
        if (name && *name) strncpy(p.name, name, PROFILE_NAME_LEN - 1);
        else               snprintf(p.name, PROFILE_NAME_LEN, "%04X:%04X", vid, pid);
        memcpy(p.channels, channels, sizeof(p.channels));
        if (cal) memcpy(p.cal, cal, sizeof(p.cal));
        p.model_id = model_id;
        if (sf) memcpy(p.sf, sf, sizeof(p.sf));
        p.trim_sound_off = trim_sound_off;
        p.panel_io_on = panel_io_on;
        p.out_sel = out_sel;
        if (timers) memcpy(p.timers, timers, sizeof(p.timers));
        if (timer_minute_call) memcpy(p.timer_minute_call, timer_minute_call, sizeof(p.timer_minute_call));
        if (rate2) memcpy(p.rate2, rate2, sizeof(p.rate2));
        if (chout) memcpy(p.chout, chout, sizeof(p.chout));
        if (talarm) memcpy(p.talarm, talarm, sizeof(p.talarm));
        if (ls) memcpy(p.ls, ls, sizeof(p.ls));
        if (mixl) memcpy(p.mixl, mixl, sizeof(p.mixl));

        char path[24];
        makePath(path, sizeof(path), vid, pid);
        return fsWriteFile(path, PROFILE_DIR "/tmp", &p, sizeof(p));
    }

    // Csak a profil kimenetét írja át (a többi mentetlen módosítás nem kerül a fájlba). Régebbi, rövidebb
    // fájlnál a teljes, mai hosszú alakot írja vissza (a hiányzó részek alapértékkel).
    bool setOutSel(uint16_t vid, uint16_t pid, uint8_t out_sel) {
        if (!_ok) return false;
        char path[24];
        makePath(path, sizeof(path), vid, pid);
        DeviceProfile p{};
        long got = fsReadFile(path, &p, sizeof(p));
        if (got < (long)sizeof(uint32_t) || p.magic != PROFILE_MAGIC) return false;
        if (got >= (long)(offsetof(DeviceProfile, out_sel) + sizeof(p.out_sel)))
            return fsPatchFile(path, (long)offsetof(DeviceProfile, out_sel), &out_sel, sizeof out_sel);
        p.out_sel = out_sel;
        return fsWriteFile(path, PROFILE_DIR "/tmp", &p, sizeof(p));
    }

    bool remove(uint16_t vid, uint16_t pid) {
        if (!_ok) return false;
        char path[24];
        makePath(path, sizeof(path), vid, pid);
        return fsRemove(path);
    }

    // Rename in place: only the name bytes are rewritten, so an older, shorter
    // file keeps its size (and therefore keeps being read as "no special
    // functions / timers in here").
    bool rename(uint16_t vid, uint16_t pid, const char* name) {
        if (!_ok || !name || !*name) return false;
        char path[24];
        makePath(path, sizeof(path), vid, pid);
        char buf[PROFILE_NAME_LEN] = {};
        strncpy(buf, name, PROFILE_NAME_LEN - 1);
        return fsPatchFile(path, (long)offsetof(DeviceProfile, name), buf, sizeof(buf));
    }

    bool exists(uint16_t vid, uint16_t pid) {
        if (!_ok) return false;
        char path[24];
        makePath(path, sizeof(path), vid, pid);
        return fsExists(path);
    }

    // ── Enumerate saved profiles ────────────────────────────────────────────
    uint8_t list(ProfileInfo* out, uint8_t max) {
        if (!_ok) return 0;
        uint8_t n = 0;
        char dpath[64]; fsPath(dpath, sizeof dpath, PROFILE_DIR);
        DIR* dir = opendir(dpath);
        if (!dir) return 0;
        // Sorted by file name (VID/PID), so the list order does not depend on the filesystem.
        char names[MAX_PROFILES * 2][12]; uint8_t nn = 0;
        while (struct dirent* e = readdir(dir)) {
            if (strlen(e->d_name) != 8 || nn >= MAX_PROFILES * 2) continue;   // VVVVPPPP, nothing else (tmp files)
            snprintf(names[nn++], sizeof names[0], "%s", e->d_name);
        }
        closedir(dir);
        for (uint8_t i = 1; i < nn; i++)
            for (uint8_t j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) {
                char t[12]; memcpy(t, names[j], 12); memcpy(names[j], names[j - 1], 12); memcpy(names[j - 1], t, 12);
            }
        for (uint8_t i = 0; i < nn && n < max; i++) {
            char rel[24]; snprintf(rel, sizeof rel, PROFILE_DIR "/%s", names[i]);
            DeviceProfile p{};
            long got = fsReadFile(rel, &p, sizeof(p));
            if (got >= (long)sizeof(uint32_t) && p.magic == PROFILE_MAGIC) {
                out[n].vid = p.vid;
                out[n].pid = p.pid;
                out[n].out_sel = (got >= (long)(offsetof(DeviceProfile, out_sel) + sizeof(p.out_sel)) && p.out_sel <= 3) ? p.out_sel : 0;
                memcpy(out[n].name, p.name, PROFILE_NAME_LEN);
                out[n].name[PROFILE_NAME_LEN - 1] = 0;
                n++;
            }
        }
        return n;
    }

private:
    bool _ok = false;
    static void makePath(char* buf, size_t sz, uint16_t vid, uint16_t pid) {
        snprintf(buf, sz, PROFILE_DIR "/%04X%04X", vid, pid);
    }
};
