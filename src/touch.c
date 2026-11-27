#include "touch.h"

#include "hardware/gpio.h"
#include "hardware/i2c.h"
#include "pico/stdlib.h"

#define TOUCH_I2C I2C_INSTANCE(PRESTO_TOUCH_I2C)
#define TOUCH_SDA PRESTO_TOUCH_SDA_PIN
#define TOUCH_SCL PRESTO_TOUCH_SCL_PIN
#define TOUCH_INT PRESTO_TOUCH_INT_PIN
#define TOUCH_RESET PRESTO_TOUCH_RESET_PIN
#define TOUCH_ADDR 0x48

// Debounce: the controller sometimes reports a lift for one poll in the
// middle of a press (and I2C reads fail now and then). A change is accepted
// only after it has been seen on several consecutive polls (10 ms apart).
#define DOWN_POLLS 2 // 20 ms to accept a touch
#define UP_POLLS 4   // 40 ms to accept a release
#define MAX_ERRORS 10

static touch_point_t stable;      // what we report
static bool raw_down;             // last successful reading
static int16_t raw_x, raw_y;
static int pending;               // consecutive polls disagreeing with `stable`
static int errors;
static uint32_t total_errors, total_glitches;

void touch_init(void) {
    gpio_init(TOUCH_RESET); // keep the FT6236 out of reset
    gpio_set_dir(TOUCH_RESET, GPIO_OUT);
    gpio_put(TOUCH_RESET, 1);
    i2c_init(TOUCH_I2C, 400 * 1000);
    gpio_set_function(TOUCH_SDA, GPIO_FUNC_I2C);
    gpio_set_function(TOUCH_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(TOUCH_SDA);
    gpio_pull_up(TOUCH_SCL);
    gpio_init(TOUCH_INT);
    gpio_set_dir(TOUCH_INT, GPIO_IN);
    gpio_pull_up(TOUCH_INT);
}

static void read_raw(void) {
    uint8_t reg = 0, buf[15];
    if (i2c_write_timeout_us(TOUCH_I2C, TOUCH_ADDR, &reg, 1, true, 2000) != 1 ||
        i2c_read_timeout_us(TOUCH_I2C, TOUCH_ADDR, buf, sizeof buf, false, 4000) != sizeof buf) {
        total_errors++;
        if (++errors > MAX_ERRORS) raw_down = false; // controller gone: release
        return;                                      // otherwise keep the last reading
    }
    errors = 0;
    raw_down = false;
    int n = buf[2] & 0x0f;
    for (int i = 0; i < n && i < 2; i++) {
        const uint8_t *d = &buf[3 + 6 * i];
        if ((d[2] >> 4) != 0) continue; // only the first finger
        int event = d[0] >> 6;          // 0 down, 1 up, 2 contact, 3 none
        raw_x = (int16_t)(((d[0] & 0x0f) << 8) | d[1]);
        raw_y = (int16_t)(((d[2] & 0x0f) << 8) | d[3]);
        raw_down = event == 0 || event == 2;
    }
}

void touch_poll(touch_point_t *p) {
    if (!gpio_get(TOUCH_INT) || raw_down || stable.down) read_raw();
    else raw_down = false;

    if (raw_down != stable.down) {
        if (++pending >= (raw_down ? DOWN_POLLS : UP_POLLS)) {
            stable.down = raw_down;
            pending = 0;
        }
    } else {
        if (pending) total_glitches++; // a change that did not last
        pending = 0;
    }
    if (raw_down) { // follow the finger (also gives the press position)
        stable.x = raw_x;
        stable.y = raw_y;
    }
    *p = stable;
}

void touch_stats(uint32_t *i2c_errors, uint32_t *glitches) {
    *i2c_errors = total_errors;
    *glitches = total_glitches;
}
