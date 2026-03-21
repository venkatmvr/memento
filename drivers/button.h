#pragma once
#include <stdbool.h>

// GP26 button, active-low with internal pull-up
void button_init(void);
bool button_is_pressed(void);
