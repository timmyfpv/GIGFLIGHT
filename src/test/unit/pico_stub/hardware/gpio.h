// The part of the pico-sdk that exti_pico.c uses, for exti_pico_unittest.cc
#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef unsigned int uint;

#define GPIO_IRQ_LEVEL_LOW  0x1u
#define GPIO_IRQ_LEVEL_HIGH 0x2u
#define GPIO_IRQ_EDGE_FALL  0x4u
#define GPIO_IRQ_EDGE_RISE  0x8u

typedef void (*gpio_irq_callback_t)(uint gpio, uint32_t event_mask);

void gpio_init(uint gpio);
void gpio_acknowledge_irq(uint gpio, uint32_t events);
void gpio_set_irq_enabled(uint gpio, uint32_t events, bool enabled);
void gpio_set_irq_callback(gpio_irq_callback_t callback);
