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

static touch_point_t last;
static int errors;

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

void touch_poll(touch_point_t *p) {
    if (gpio_get(TOUCH_INT) && !last.down) {
        *p = last;
        return;
    }
    uint8_t reg = 0, buf[15];
    if (i2c_write_timeout_us(TOUCH_I2C, TOUCH_ADDR, &reg, 1, true, 2000) != 1 ||
        i2c_read_timeout_us(TOUCH_I2C, TOUCH_ADDR, buf, sizeof buf, false, 4000) != sizeof buf) {
        // The controller NACKs now and then: keep the previous state, but
        // release a held touch if it keeps failing.
        if (++errors > 5) last.down = false;
        *p = last;
        return;
    }
    errors = 0;
    last.down = false;
    int n = buf[2] & 0x0f;
    for (int i = 0; i < n && i < 2; i++) {
        const uint8_t *d = &buf[3 + 6 * i];
        if ((d[2] >> 4) != 0) continue; // only the first finger
        int event = d[0] >> 6;          // 0 down, 1 up, 2 contact, 3 none
        last.x = ((d[0] & 0x0f) << 8) | d[1];
        last.y = ((d[2] & 0x0f) << 8) | d[3];
        last.down = event == 0 || event == 2;
    }
    *p = last;
}
