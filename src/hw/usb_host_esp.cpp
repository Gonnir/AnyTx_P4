// ═══════════════════════════════════════════════════════════════════════════════
//  USB host on the high-speed OTG port of the ESP32-P4 (ESP-IDF USB Host Library)
//
//  Instead of the TinyUSB-based RP2040 version. Two tasks:
//    usb_lib   – the library's event handler (port connection, enumeration)
//    usb_cli   – the client: opening a new device, claiming interfaces, reading the HID report descriptor,
//                continuously restarting the IN transfers, handling removal, recovering from stalls
//  The usbcb_* functions only "stage" the incoming reports; decoding runs in the engine's task.
//
//  One game device is handled at a time (like the RP2040 version), but several interfaces of one device too
//  (two-port PS2 adapters show two HID interfaces, see AppConfig.hid_port).
// ═══════════════════════════════════════════════════════════════════════════════
#include "log.h"
#include <Arduino.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "usb/usb_host.h"
#include "../engine/usb_host_if.h"
#include "../engine/usb_diag.h"
#include "board_pins.h"

namespace {

constexpr int MAX_DEV = 2;
constexpr int MAX_ITF = 6;

enum ItfKind : uint8_t { K_NONE = 0, K_HID, K_XINPUT, K_GIP, K_CDC };

struct Itf {
    ItfKind  kind = K_NONE;
    uint8_t  num = 0, inst = 0;
    uint8_t  ep_in = 0, ep_out = 0;
    uint16_t mps_in = 0, mps_out = 0, rd_len = 0;   // rd_len: length of the HID report descriptor
    uint8_t  comm_itf = 0xFF;                         // CDC: number of the control interface
    usb_transfer_t* xin = nullptr;
    usb_transfer_t* xout = nullptr;
    volatile bool in_busy = false, out_busy = false;
    volatile uint32_t last_rx = 0;
    uint32_t last_fix = 0;
    bool claimed = false;
};

struct Dev {
    bool used = false;
    uint8_t addr = 0;
    usb_device_handle_t h = nullptr;
    uint16_t vid = 0, pid = 0;
    Itf itf[MAX_ITF];
    uint8_t nitf = 0;
    bool announced = false;
    volatile bool gone = false;
};

usb_host_client_handle_t g_client = nullptr;
Dev g_dev[MAX_DEV];
volatile uint8_t  g_new_addr[4]; volatile uint8_t g_new_n = 0;
volatile uint32_t g_beat = 0;
volatile bool     g_stall_recovery = false;
volatile bool     g_xinput_on = false;

// ── synchronous helper of the control transfer (EP0): in the client task, pumping its own events ──
volatile bool g_ctrl_done = false; volatile int g_ctrl_status = 0; volatile int g_ctrl_len = 0;
usb_transfer_t* g_ctrl = nullptr;
constexpr int CTRL_MAX = 1024;

void ctrl_cb(usb_transfer_t* x) { g_ctrl_status = x->status; g_ctrl_len = x->actual_num_bytes; g_ctrl_done = true; }

// IN: the returned data is copied to the start of the buffer. Returns: number of data bytes, -1 on error.
int ctrl_sync(Dev& d, uint8_t bmRequestType, uint8_t bRequest, uint16_t wValue, uint16_t wIndex,
              uint8_t* data, uint16_t wLength, uint32_t timeout_ms = 500) {
    if (!g_ctrl || wLength > CTRL_MAX) return -1;
    usb_setup_packet_t* s = (usb_setup_packet_t*)g_ctrl->data_buffer;
    s->bmRequestType = bmRequestType; s->bRequest = bRequest; s->wValue = wValue; s->wIndex = wIndex; s->wLength = wLength;
    bool in = bmRequestType & 0x80;
    if (!in && wLength && data) memcpy(g_ctrl->data_buffer + sizeof(usb_setup_packet_t), data, wLength);
    g_ctrl->num_bytes = sizeof(usb_setup_packet_t) + wLength;
    g_ctrl->device_handle = d.h; g_ctrl->bEndpointAddress = 0; g_ctrl->callback = ctrl_cb; g_ctrl->context = nullptr;
    g_ctrl->timeout_ms = timeout_ms;
    g_ctrl_done = false;
    if (usb_host_transfer_submit_control(g_client, g_ctrl) != ESP_OK) return -1;
    uint32_t t0 = millis();
    while (!g_ctrl_done && millis() - t0 < timeout_ms + 200) { g_beat++; usb_host_client_handle_events(g_client, pdMS_TO_TICKS(5)); }
    if (!g_ctrl_done || g_ctrl_status != USB_TRANSFER_STATUS_COMPLETED) return -1;
    int n = g_ctrl_len - (int)sizeof(usb_setup_packet_t);
    if (n < 0) n = 0;
    if (in && data && n) memcpy(data, g_ctrl->data_buffer + sizeof(usb_setup_packet_t), n);
    return n;
}

// ── asynchronous control request (SET_REPORT enabling the DS3): freed by the callback ──
void async_ctrl_cb(usb_transfer_t* x) { usb_host_transfer_free(x); }

Dev* dev_by_addr(uint8_t addr) { for (auto& d : g_dev) if (d.used && d.addr == addr) return &d; return nullptr; }

// ── IN transfers ─────────────────────────────────────────────────────────────────
void submit_in(Dev& d, Itf& it);

void in_cb(usb_transfer_t* x) {
    Dev* d = (Dev*)x->context;
    Itf* it = nullptr;
    for (auto& i : d->itf) if (i.xin == x) { it = &i; break; }
    if (!it) return;
    it->in_busy = false;
    if (x->status == USB_TRANSFER_STATUS_COMPLETED) {
        const uint8_t* r = x->data_buffer; uint16_t n = (uint16_t)x->actual_num_bytes;
        it->last_rx = millis();
        switch (it->kind) {
            case K_HID:    usbcb_hid_report(d->addr, it->inst, r, n); break;
            case K_XINPUT: if (n >= 14) usbcb_xinput_report(d->addr, false, r, n); break;
            case K_GIP:    if (n >= 16) usbcb_xinput_report(d->addr, true, r, n); break;
            case K_CDC:    if (n) usbcb_cdc_rx(r, n); break;
            default: break;
        }
    } else if (x->status == USB_TRANSFER_STATUS_NO_DEVICE || x->status == USB_TRANSFER_STATUS_CANCELED) {
        return;                                    // removal / shutdown: not restarted
    } else {
        g_diag.xfer_fail++;
    }
    if (!d->gone) submit_in(*d, *it);              // the next report should already be requested
}

void submit_in(Dev& d, Itf& it) {
    if (!it.xin || it.in_busy || d.gone) return;
    it.xin->device_handle = d.h; it.xin->bEndpointAddress = it.ep_in; it.xin->callback = in_cb; it.xin->context = &d;
    it.xin->num_bytes = it.mps_in; it.xin->timeout_ms = 0;
    it.in_busy = true;
    if (usb_host_transfer_submit(it.xin) == ESP_OK) g_diag.arm_ok++;
    else { it.in_busy = false; g_diag.arm_fail++; }
}

void out_cb(usb_transfer_t* x) {
    Dev* d = (Dev*)x->context;
    for (auto& i : d->itf) if (i.xout == x) i.out_busy = false;
}
void send_out(Dev& d, Itf& it, const uint8_t* p, uint16_t n) {
    if (!it.xout || it.out_busy || n > it.mps_out) return;
    memcpy(it.xout->data_buffer, p, n);
    it.xout->device_handle = d.h; it.xout->bEndpointAddress = it.ep_out; it.xout->callback = out_cb; it.xout->context = &d;
    it.xout->num_bytes = n; it.xout->timeout_ms = 0;
    it.out_busy = true;
    if (usb_host_transfer_submit(it.xout) != ESP_OK) it.out_busy = false;
}

// ── opening a device ────────────────────────────────────────────────────────────
static const uint8_t GIP_HELLO[]   = { 0x05, 0x20, 0x00, 0x01, 0x00 };   // Xbox One: sends no data without this
static const uint8_t X360_LED_P1[] = { 0x01, 0x03, 0x06 };               // Xbox 360: player 1 LED

void parse_config(Dev& d, const usb_config_desc_t* cd) {
    const uint8_t* p = (const uint8_t*)cd;
    int total = cd->wTotalLength;
    Itf* cur = nullptr; uint8_t cdc_comm = 0xFF; uint8_t hid_inst = 0;
    for (int i = 0; i + 2 <= total; ) {
        uint8_t len = p[i], type = p[i + 1];
        if (len < 2 || i + len > total) break;
        const uint8_t* q = p + i;
        if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= 9) {
            cur = nullptr;
            uint8_t num = q[2], alt = q[3], cls = q[5], sub = q[6], proto = q[7];
            if (alt != 0 || d.nitf >= MAX_ITF) { i += len; continue; }
            ItfKind k = K_NONE;
            if (cls == 0x03) k = K_HID;
            else if (cls == 0xFF && sub == 0x5D && proto == 0x01) k = K_XINPUT;
            else if (cls == 0xFF && sub == 0x47 && proto == 0xD0) k = K_GIP;
            else if (cls == 0x02 && sub == 0x02) cdc_comm = num;          // CDC-ACM control interface
            else if (cls == 0x0A) k = K_CDC;
            if (k != K_NONE) {
                cur = &d.itf[d.nitf++]; *cur = Itf{};
                cur->kind = k; cur->num = num; cur->comm_itf = cdc_comm;
                if (k == K_HID) cur->inst = hid_inst++;
            }
        } else if (cur && type == 0x21 && cur->kind == K_HID && len >= 9) {          // HID descriptor
            for (int k = 0; k < q[5] && 6 + k * 3 + 2 < len; k++)
                if (q[6 + k * 3] == 0x22) cur->rd_len = (uint16_t)(q[7 + k * 3] | (q[8 + k * 3] << 8));
        } else if (cur && type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && len >= 7) {
            uint8_t addr = q[2], attr = q[3] & 0x03; uint16_t mps = (uint16_t)((q[4] | (q[5] << 8)) & 0x07FF);
            bool want = (cur->kind == K_CDC) ? (attr == USB_BM_ATTRIBUTES_XFER_BULK) : (attr == USB_BM_ATTRIBUTES_XFER_INT);
            if (want) {
                if ((addr & 0x80) && !cur->ep_in) { cur->ep_in = addr; cur->mps_in = mps ? mps : 64; }
                else if (!(addr & 0x80) && !cur->ep_out) { cur->ep_out = addr; cur->mps_out = mps ? mps : 64; }
            }
        }
        i += len;
    }
}

void close_dev(Dev& d);

void open_dev(uint8_t addr) {
    Dev* slot = nullptr; for (auto& d : g_dev) if (!d.used) { slot = &d; break; }
    if (!slot) return;
    Dev& d = *slot; d = Dev{};
    if (usb_host_device_open(g_client, addr, &d.h) != ESP_OK) return;
    d.used = true; d.addr = addr;
    const usb_device_desc_t* dd = nullptr; const usb_config_desc_t* cd = nullptr;
    if (usb_host_get_device_descriptor(d.h, &dd) != ESP_OK || usb_host_get_active_config_descriptor(d.h, &cd) != ESP_OK) { close_dev(d); return; }
    d.vid = dd->idVendor; d.pid = dd->idProduct;
    parse_config(d, cd);

    // Only the usable interfaces are claimed; a hub or an unsupported device is not a "controller".
    uint8_t usable = 0;
    for (int i = 0; i < d.nitf; i++) {
        Itf& it = d.itf[i];
        if (!it.ep_in) { it.kind = K_NONE; continue; }
        if (usb_host_interface_claim(g_client, d.h, it.num, 0) != ESP_OK) { it.kind = K_NONE; continue; }
        it.claimed = true;
        uint16_t inlen = it.mps_in; if (inlen < 8) inlen = 8;
        if (usb_host_transfer_alloc(inlen, 0, &it.xin) != ESP_OK) { it.xin = nullptr; it.kind = K_NONE; continue; }
        if (it.ep_out) usb_host_transfer_alloc(it.mps_out < 32 ? 32 : it.mps_out, 0, &it.xout);
        usable++;
    }
    g_diag.last_vid = d.vid; g_diag.last_pid = d.pid;
    if (!usable) { close_dev(d); return; }

    usbcb_mount(d.addr, d.vid, d.pid);
    d.announced = true;

    for (int i = 0; i < d.nitf; i++) {
        Itf& it = d.itf[i];
        switch (it.kind) {
            case K_HID: {
                ctrl_sync(d, 0x21, 0x0A, 0, it.num, nullptr, 0, 200);           // SET_IDLE(0): some devices answer with a STALL, that is fine
                static uint8_t rd[CTRL_MAX];
                int n = -1;
                if (it.rd_len && it.rd_len <= CTRL_MAX)
                    for (int tries = 0; tries < 3 && n < 0; tries++)
                        n = ctrl_sync(d, 0x81, 0x06, 0x2200, it.num, rd, it.rd_len);   // GET_DESCRIPTOR(Report)
                g_diag.desc_len = (uint16_t)(n > 0 ? n : 0);
                usbcb_hid_mount(d.addr, it.inst, n > 0 ? rd : nullptr, (uint16_t)(n > 0 ? n : 0));
                it.last_rx = millis();
                submit_in(d, it);
                break;
            }
            case K_XINPUT: case K_GIP: {
                bool gip = it.kind == K_GIP;
                g_xinput_on = true;
                g_diag.xinput_open = true; if (it.ep_out) g_diag.xinput_out = true;
                usbcb_xinput_mount(d.addr, gip);
                if (it.ep_out) send_out(d, it, gip ? GIP_HELLO : X360_LED_P1, gip ? sizeof GIP_HELLO : sizeof X360_LED_P1);
                submit_in(d, it);
                break;
            }
            case K_CDC: {
                // 400000 baud 8N1 (the T8L's CRSF serial mode), DTR+RTS
                uint8_t lc[7] = { 0x80, 0x1A, 0x06, 0x00, 0, 0, 8 };
                uint8_t ci = it.comm_itf != 0xFF ? it.comm_itf : (uint8_t)(it.num ? it.num - 1 : 0);
                ctrl_sync(d, 0x21, 0x20, 0, ci, lc, sizeof lc);                // SET_LINE_CODING
                ctrl_sync(d, 0x21, 0x22, 0x0003, ci, nullptr, 0);              // SET_CONTROL_LINE_STATE
                usbcb_cdc_mount(d.addr);
                submit_in(d, it);
                break;
            }
            default: break;
        }
    }
}

void close_dev(Dev& d) {
    if (!d.used) return;
    d.gone = true;
    for (int i = 0; i < d.nitf; i++) {
        Itf& it = d.itf[i];
        if (it.claimed) {
            if (it.ep_in)  { usb_host_endpoint_halt(d.h, it.ep_in);  usb_host_endpoint_flush(d.h, it.ep_in); }
            if (it.ep_out) { usb_host_endpoint_halt(d.h, it.ep_out); usb_host_endpoint_flush(d.h, it.ep_out); }
        }
    }
    // the callbacks of the interrupted transfers run, after that they can be freed
    uint32_t t0 = millis();
    for (;;) {
        bool busy = false;
        for (int i = 0; i < d.nitf; i++) busy |= d.itf[i].in_busy || d.itf[i].out_busy;
        if (!busy || millis() - t0 > 300) break;
        g_beat++;
        usb_host_client_handle_events(g_client, pdMS_TO_TICKS(5));
    }
    bool had_x = false;
    for (int i = 0; i < d.nitf; i++) {
        Itf& it = d.itf[i];
        if (d.announced) {
            if (it.kind == K_HID) usbcb_hid_umount(d.addr, it.inst);
            if (it.kind == K_CDC) usbcb_cdc_umount(d.addr);
            if (it.kind == K_XINPUT || it.kind == K_GIP) { usbcb_xinput_umount(d.addr); had_x = true; }
        }
        if (it.xin)  usb_host_transfer_free(it.xin);
        if (it.xout) usb_host_transfer_free(it.xout);
        if (it.claimed) usb_host_interface_release(g_client, d.h, it.num);
    }
    if (had_x) { g_xinput_on = false; g_diag.xinput_open = false; g_diag.xinput_out = false; }
    if (d.announced) usbcb_umount(d.addr);
    usb_host_device_close(g_client, d.h);
    d = Dev{};
}

// ── recovering a stalled IN endpoint (AppConfig.stall_recovery, as in the RP2040's loop1) ──
constexpr uint32_t HID_QUIET_MS = 3000, HID_ABORT_MS = 1000;
void stall_check() {
    if (!g_stall_recovery) return;
    uint32_t now = millis();
    for (auto& d : g_dev) {
        if (!d.used || d.gone) continue;
        for (int i = 0; i < d.nitf; i++) {
            Itf& it = d.itf[i];
            if (it.kind != K_HID || !it.xin) continue;
            if (now - it.last_rx <= HID_QUIET_MS || now - it.last_fix <= HID_ABORT_MS) continue;
            it.last_fix = now;
            if (it.in_busy) {
                usb_host_endpoint_halt(d.h, it.ep_in);
                usb_host_endpoint_flush(d.h, it.ep_in);
                uint32_t t0 = millis();
                while (it.in_busy && millis() - t0 < 50) usb_host_client_handle_events(g_client, pdMS_TO_TICKS(2));
                usb_host_endpoint_clear(d.h, it.ep_in);
            }
            submit_in(d, it);
            g_diag.aborts++;
            if (now - it.last_rx > HID_QUIET_MS * 2) g_diag.hid_stuck++;
        }
    }
}

void client_cb(const usb_host_client_event_msg_t* msg, void*) {
    if (msg->event == USB_HOST_CLIENT_EVENT_NEW_DEV) {
        if (g_new_n < sizeof g_new_addr) g_new_addr[g_new_n++] = msg->new_dev.address;
    } else if (msg->event == USB_HOST_CLIENT_EVENT_DEV_GONE) {
        for (auto& d : g_dev) if (d.used && d.h == msg->dev_gone.dev_hdl) d.gone = true;
    }
}

void lib_task(void*) {
    for (;;) {
        uint32_t flags = 0;
        usb_host_lib_handle_events(portMAX_DELAY, &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS) usb_host_device_free_all();
    }
}

void client_task(void*) {
    usb_host_client_config_t cc = {};
    cc.is_synchronous = false;
    cc.max_num_event_msg = 8;
    cc.async.client_event_callback = client_cb;
    cc.async.callback_arg = nullptr;
    if (usb_host_client_register(&cc, &g_client) != ESP_OK) { Log.println("usb: client register failed"); vTaskDelete(nullptr); }
    usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + CTRL_MAX, 0, &g_ctrl);
    for (;;) {
        g_beat++;
        usb_host_client_handle_events(g_client, pdMS_TO_TICKS(4));
        while (g_new_n) {
            uint8_t a = g_new_addr[0];
            for (int i = 1; i < g_new_n; i++) g_new_addr[i - 1] = g_new_addr[i];
            g_new_n--;
            open_dev(a);
        }
        for (auto& d : g_dev) if (d.used && d.gone) close_dev(d);
        stall_check();
    }
}

} // namespace

bool usbh_begin() {
    usb_host_config_t hc = {};
    hc.skip_phy_setup = false;
    hc.intr_flags = ESP_INTR_FLAG_LEVEL1;
    hc.peripheral_map = 0;                      // 0 = the default: the high-speed (HS) OTG on the P4
    if (usb_host_install(&hc) != ESP_OK) { Log.println("usb: host install failed"); return false; }
    xTaskCreatePinnedToCore(lib_task, "usb_lib", 4096, nullptr, 7, nullptr, 1);
    xTaskCreatePinnedToCore(client_task, "usb_cli", 6144, nullptr, 6, nullptr, 1);
    Log.println("usb: host started on " BOARD_USB_PORT);
    return true;
}

bool usbh_hid_set_report(uint8_t dev, uint8_t inst, uint8_t report_id, uint8_t type, const uint8_t* data, uint16_t len) {
    Dev* d = dev_by_addr(dev); if (!d || !g_client) return false;
    Itf* it = nullptr; for (int i = 0; i < d->nitf; i++) if (d->itf[i].kind == K_HID && d->itf[i].inst == inst) it = &d->itf[i];
    if (!it) return false;
    usb_transfer_t* x = nullptr;
    if (usb_host_transfer_alloc(sizeof(usb_setup_packet_t) + len, 0, &x) != ESP_OK) return false;
    usb_setup_packet_t* s = (usb_setup_packet_t*)x->data_buffer;
    s->bmRequestType = 0x21; s->bRequest = 0x09; s->wValue = (uint16_t)((type << 8) | report_id); s->wIndex = it->num; s->wLength = len;
    memcpy(x->data_buffer + sizeof(usb_setup_packet_t), data, len);
    x->num_bytes = sizeof(usb_setup_packet_t) + len; x->device_handle = d->h; x->bEndpointAddress = 0;
    x->callback = async_ctrl_cb; x->context = nullptr; x->timeout_ms = 500;
    if (usb_host_transfer_submit_control(g_client, x) != ESP_OK) { usb_host_transfer_free(x); return false; }
    return true;
}
void     usbh_set_stall_recovery(bool en) { g_stall_recovery = en; }
bool     usbh_xinput_active() { return g_xinput_on; }
uint32_t usbh_heartbeat() { return g_beat; }
