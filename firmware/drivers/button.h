#pragma once
#include <stdbool.h>

// GP26 encoder SW, active-high with internal pull-down
void button_init(void);
bool button_is_pressed(void);
