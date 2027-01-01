// See gpio.h
#pragma once

#include <stdbool.h>

#define IO_IRQ_BANK0 21

void irq_set_enabled(unsigned int num, bool enabled);
