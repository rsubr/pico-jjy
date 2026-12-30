#include "carrier.h"

#include <math.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "tx.pio.h"

#define SEG(pins, cycles) ((uint32_t)(pins) | ((uint32_t)((cycles) - 3) << 2))
#define HALF (CARRIER_PERIOD / 2)
#define D CARRIER_LOW_CYCLES

// One carrier period each, always four segments. Must stay in RAM (not const): DMA
// reads it continuously, including while the config drive erases or programs flash.
static uint32_t wave[3][4] = {
    [JJY_OFF] = {SEG(0, HALF / 2), SEG(0, HALF / 2), SEG(0, HALF / 2), SEG(0, HALF / 2)},
    // GP1 lags GP0 by D cycles: both pins stay driven, differential pulses are D wide
    [JJY_LOW] = {SEG(1, D), SEG(3, HALF - D), SEG(2, D), SEG(0, HALF - D)},
    [JJY_FULL] = {SEG(1, HALF / 2), SEG(1, HALF / 2), SEG(2, HALF / 2), SEG(2, HALF / 2)},
};

// Read by the control DMA channel at the end of every period
static const uint32_t *volatile wave_ptr = wave[JJY_OFF];

static PIO const tx_pio = pio0, probe_pio = pio1;
static uint tx_sm, probe_sm, probe_offset;
static int data_ch, ctrl_ch, probe_ch;

#define PROBE_PERIODS 4
#define PROBE_SAMPLES (PROBE_PERIODS * CARRIER_PERIOD)
#define PROBE_WORDS (PROBE_SAMPLES / 16)
static uint32_t probe_buf[PROBE_WORDS];
static float cos_tab[CARRIER_PERIOD], sin_tab[CARRIER_PERIOD];

static void pins_idle(void) {
    for (uint pin = CARRIER_PIN_BASE; pin < CARRIER_PIN_BASE + 2; pin++) {
        gpio_init(pin);                 // SIO, output latch low
        gpio_set_dir(pin, GPIO_OUT);
        gpio_set_drive_strength(pin, GPIO_DRIVE_STRENGTH_12MA);
    }
}

void carrier_init(void) {
    hard_assert(clock_get_hz(clk_sys) == CARRIER_SYS_HZ);
    pins_idle();

    tx_sm = pio_claim_unused_sm(tx_pio, true);
    uint offset = pio_add_program(tx_pio, &wave_program);
    wave_program_init(tx_pio, tx_sm, offset, CARRIER_PIN_BASE);

    data_ch = dma_claim_unused_channel(true);
    ctrl_ch = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(data_ch);
    channel_config_set_dreq(&c, pio_get_dreq(tx_pio, tx_sm, true));
    channel_config_set_chain_to(&c, ctrl_ch);
    dma_channel_configure(data_ch, &c, &tx_pio->txf[tx_sm], wave[JJY_OFF], 4, false);
    c = dma_channel_get_default_config(ctrl_ch);
    channel_config_set_read_increment(&c, false);
    dma_channel_configure(ctrl_ch, &c, &dma_hw->ch[data_ch].al3_read_addr_trig, &wave_ptr, 1, false);
    dma_channel_start(ctrl_ch);
    pio_sm_set_enabled(tx_pio, tx_sm, true);

    probe_sm = pio_claim_unused_sm(probe_pio, true);
    probe_offset = pio_add_program(probe_pio, &probe_program);
    probe_ch = dma_claim_unused_channel(true);
    for (int i = 0; i < CARRIER_PERIOD; i++) {
        float a = 2.0f * (float)M_PI * i / CARRIER_PERIOD;
        cos_tab[i] = cosf(a);
        sin_tab[i] = sinf(a);
    }
}

void carrier_set(jjy_level_t level) {
    wave_ptr = wave[level];
}

void carrier_enable(bool on) {
    if (on) {
        for (uint pin = CARRIER_PIN_BASE; pin < CARRIER_PIN_BASE + 2; pin++) pio_gpio_init(tx_pio, pin);
    } else {
        carrier_set(JJY_OFF);
        pins_idle();
    }
}

void carrier_probe(carrier_probe_t *r) {
    probe_program_init(probe_pio, probe_sm, probe_offset, CARRIER_PIN_BASE);
    dma_channel_config c = dma_channel_get_default_config(probe_ch);
    channel_config_set_read_increment(&c, false);
    channel_config_set_write_increment(&c, true);
    channel_config_set_dreq(&c, pio_get_dreq(probe_pio, probe_sm, false));
    dma_channel_configure(probe_ch, &c, probe_buf, &probe_pio->rxf[probe_sm], PROBE_WORDS, true);
    pio_sm_set_enabled(probe_pio, probe_sm, true);
    dma_channel_wait_for_finish_blocking(probe_ch);
    pio_sm_set_enabled(probe_pio, probe_sm, false);

    int high0 = 0, high1 = 0, pos = 0, neg = 0, rises = 0, first = 0, last = 0, prev = 1;
    float re = 0, im = 0;
    for (int i = 0; i < PROBE_SAMPLES; i++) {
        uint32_t s = probe_buf[i / 16] >> (2 * (i % 16));
        int a = s & 1, b = (s >> 1) & 1, d = a - b;
        high0 += a;
        high1 += b;
        if (d > 0) pos++;
        if (d < 0) neg++;
        if (d) {
            re += d * cos_tab[i % CARRIER_PERIOD];
            im += d * sin_tab[i % CARRIER_PERIOD];
        }
        if (a && !prev) {
            if (!rises++) first = i;
            last = i;
        }
        prev = a;
    }
    r->period = rises > 1 ? (float)(last - first) / (rises - 1) : 0;
    r->duty0 = (float)high0 / PROBE_SAMPLES;
    r->duty1 = (float)high1 / PROBE_SAMPLES;
    r->diff_pos = (float)pos / PROBE_SAMPLES;
    r->diff_neg = (float)neg / PROBE_SAMPLES;
    // A full +-1 square wave has a fundamental Fourier sum of samples * 2/pi
    r->amplitude = sqrtf(re * re + im * im) / (PROBE_SAMPLES * 2.0f / (float)M_PI);
}
