#include "button.h"
#include "hardware/gpio.h"

#define BUTTON_PIN 26

void button_init(void) {
    gpio_init(BUTTON_PIN);
    gpio_set_dir(BUTTON_PIN, GPIO_IN);
    gpio_pull_down(BUTTON_PIN);
}

bool button_is_pressed(void) {
    return gpio_get(BUTTON_PIN); // active-high (encoder SW)
}
