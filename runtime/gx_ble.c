/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 tankg-fw contributors */
/* Bluetooth LE MIDI beside USB's, for a firmware that defines GX_BLE 1 before the runtime. The stack is bt/ble (Henri
 * David's, from Optimist through fm1-base), the radio felucca-bsp's chip/fm1_ble.h; how it is started follows
 * fm1-base's device/bt_own.c (Charles Vestal, MPL-2.0). Part of gx_runtime.c's unit.
 *
 *   gx_ble_start()        the radio, its calibration and the stack: once, at app_init (interrupts off, before the audio)
 *   gx_ble_poll()         main loop: starts advertising on the first pass
 *   gx_ble_on(on)         advertise / stop and disconnect
 *   gx_ble_ready()        a central is connected and listens to our MIDI
 *   gx_ble_room(), gx_ble_send(pkt), gx_ble_receive(&pkt)    USB-MIDI event packets, as usb.c's rings
 *   gx_ble_packet_max()   the largest BLE-MIDI packet the link takes (ATT MTU - 3)
 *
 * Interrupts: the stack lives in the radio's two (IRQ 45, 29). fm1-base runs them below the audio, whose block there is
 * 0.7 ms; ours is 2.9 ms and an effect may use 80 % of it, longer than the 1.25 ms a connection's start allows. So here
 * they are above the audio (4 against 3) and below the tick that serves USB (GX_TICK_PRIO 5). They use no float.
 *
 * A start that hangs or crashes ends in a reset: the next start leaves the radio off (gx_ble.state GB_FAILED) until
 * the power is cycled or another build is installed. The same if the supplies are not as the radio needs (gx_supply). No pairing: whoever is in range can connect, one at a time. */
#ifndef BLE_DEVICE_NAME
#define BLE_DEVICE_NAME GX_USB_PRODUCT
#endif
#define BLE_NAME_HEX 0
#define BLE_DIAG 0
/* 15..30 ms: what iOS grants (Apple's rules: 15 ms or more, 15 ms apart), and half the interrupts of 7.5 ms */
#define BLE_CONN_MIN 12u
#define BLE_CONN_MAX 24u
#define BLE_CONN_TIMEOUT 200u
#define BLE_HW_IRQ_PRIO 4u
#include "ble_stack.c"

enum { GB_OFF, GB_UP, GB_ON, GB_FAILED };
static struct {
    uint8_t state;                               /* GB_* */
    uint8_t uid_ok;
    int8_t scan_rc, trim_rc;                     /* the radio's calibration: 0 = good */
    uint32_t start_us;
    volatile uint32_t lost;                      /* messages in that found the ring full */
} gx_ble;

/* set (to this build's mark) while the radio starts: found set after a reset that was not a power-on, that start
 * hung or crashed. Another build tries again */
#define GB_TRYING (0x47424C45u ^ gx_build_id())
static volatile uint32_t gb_trying __attribute__((section(".noinit")));

/* two single-producer rings of USB-MIDI packets. In: one BLE packet can hold 120 messages at once */
#define GB_IQ 512u
#define GB_OQ 256u
static uint32_t gb_in[GB_IQ], gb_out[GB_OQ];
static volatile uint32_t gbi_w, gbi_r, gbo_w, gbo_r;

BLE_API int ble_app_midi_peek(uint32_t *pkt, uint32_t *t_ms)
{
    if (gbo_r == gbo_w)
        return 0;
    *pkt = gb_out[gbo_r % GB_OQ];
    *t_ms = ms & 0x1FFFu;
    return 1;
}
BLE_API void ble_app_midi_pop(void)
{
    if (gbo_r != gbo_w)
        gbo_r++;
}
BLE_API void ble_app_midi_in(uint32_t pkt, uint16_t ts, uint16_t last_ts)
{
    (void)ts, (void)last_ts;
    if (gbi_w - gbi_r >= GB_IQ) {
        gx_ble.lost++;
        return;
    }
    gb_in[gbi_w % GB_IQ] = pkt;
    RING_PUBLISH();
    gbi_w++;
}
BLE_API void ble_app_state(void) { gbo_r = gbo_w; }   /* a link came, went or began to listen: nothing stale */

static int gx_ble_ready(void) { return gx_ble.state == GB_ON && ble_midi_ready(); }
static int gx_ble_connected(void) { return gx_ble.state == GB_ON && ble_connected(); }
static uint32_t gx_ble_room(void) { return gx_ble_ready() ? GB_OQ - (gbo_w - gbo_r) : 0u; }
static uint32_t gx_ble_packet_max(void) { return ble_att_mtu() - 3u; }
static int gx_ble_send(uint32_t pkt)
{
    if (!gx_ble_room())
        return 0;
    gb_out[gbo_w % GB_OQ] = pkt;
    RING_PUBLISH();
    gbo_w++;
    return 1;
}
static int gx_ble_receive(uint32_t *pkt)
{
    if (gbi_r == gbi_w)
        return 0;
    *pkt = gb_in[gbi_r % GB_IQ];
    RING_PUBLISH();
    gbi_r++;
    return 1;
}

/* a static random address (Core Vol 6 Part B 1.3.2.1: top bits 11) from the flash's unique ID and the name: the same every time.
 * The name: a phone keeps the name it first saw at an address, and two pedals whose flash has no ID still differ */
static void gb_addr(uint8_t a[6])
{
    static const char name[] = BLE_DEVICE_NAME;
    static uint8_t uid[16];
    uint32_t h = 2166136261u, g = 0x9E3779B9u, i, f = irq_save();
    int rc = FL_FAR(fl_uid_ram)(uid);
    irq_restore(f);
    for (i = 0; i < 16u; i++) {
        if (uid[i] != 0u && uid[i] != 0xFFu)
            gx_ble.uid_ok = rc == 0;
        h = (h ^ uid[i]) * 16777619u;
        g = (g ^ uid[i]) * 2246822519u;
    }
    for (i = 0; i < sizeof name - 1u; i++) {
        h = (h ^ (uint8_t)name[i]) * 16777619u;
        g = (g ^ (uint8_t)name[i]) * 2246822519u;
    }
    for (i = 0; i < 6u; i++)
        a[i] = (uint8_t)(i < 4u ? h >> (8u * i) : g >> (8u * (i - 4u)));
    a[5] |= 0xC0u;
}

static void gx_ble_start(void)
{
    /* the SDK board's values for the constant records (fm1-base docs/bt/RF-CALIBRATION.md 3.1, 3.3, 3.4); 187 is measured */
    static const struct ble_rf_trims trims = {{0x0B, 0x0B}, {1, 7, 4, 7, 11, 1, 7}, {0}, {0}};
    uint8_t addr[6];
    uint32_t t0 = fm1_ticks();
    if (gb_trying == GB_TRYING && !(fm1_boot.p3_rst & 3u)) {
        gx_ble.state = GB_FAILED;                /* (left set: off at every restart until a power-on) */
        return;
    }
#if GX_STOCK_SUPPLY
    if (!gx_supply_now) {
        gx_ble.state = GB_FAILED;
        return;
    }
#endif
    gb_trying = GB_TRYING;
    fm1_wdt_feed();
    gb_addr(addr);
    ble_init(addr, 1);
    fm1_ble_irq_attach(BLE_HW_IRQ_PRIO);
    fm1_ble_irqs_hold(1);
    fm1_rf_cal_on = 1;
    ble_hw_wl82_start(&trims);
    gx_ble.scan_rc = (int8_t)fm1_rfc_scan_rc;
    gx_ble.trim_rc = (int8_t)fm1_rfc_trim_rc;
    fm1_wdt_feed();
    gb_trying = 0;
    gx_ble.start_us = (fm1_ticks() - t0) / FM1_TICKS_PER_US;
    gx_ble.state = GB_UP;
}

static void gx_ble_on(int on)
{
    if (gx_ble.state != GB_UP && gx_ble.state != GB_ON)
        return;
    fm1_ble_irqs_hold(1);
    ble_enable(on);
    fm1_ble_irqs_hold(0);
    gx_ble.state = on ? GB_ON : GB_UP;
}

static void gx_ble_poll(void)
{
    static uint8_t begun;
    if (!begun) {
        begun = 1;
        gx_ble_on(1);
    }
}

static void gx_ble_status(void)
{
    gx_putd("ble=", gx_ble.state == GB_FAILED ? 9u : gx_ble.state != GB_ON ? 0u : gx_ble_ready() ? 3u : gx_ble_connected() ? 2u : 1u);
    gx_putd("ble_start_us=", gx_ble.start_us);
    gx_puthex("ble_cal=", (uint32_t)(uint8_t)gx_ble.scan_rc << 8 | (uint8_t)gx_ble.trim_rc);
    gx_putd("ble_uid=", gx_ble.uid_ok);
    if (gx_ble_connected()) {
        gx_putd("ble_mtu=", ble_att_mtu());
        gx_putd("ble_iv=", ble_ll_interval());   /* x 1.25 ms */
    }
    gx_putd("ble_lost=", gx_ble.lost);
    gx_putd("ble_isr_max_us=", ble_hw_stat.isr_max_ticks / FM1_TICKS_PER_US);   /* the longest interrupt since the last line */
    ble_hw_stat.isr_max_ticks = 0;
}
