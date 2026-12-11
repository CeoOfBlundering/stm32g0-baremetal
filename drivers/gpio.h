//
// Shared GPIO register field encodings (RM0444 ch.7).
// CMSIS provides bit positions/masks (e.g. GPIO_MODER_MODE2_Pos) but not the
// 2-bit field values, so every driver shares these constants instead of repeating them.
//

#ifndef STM32_BAREMETAL_GPIO_H
#define STM32_BAREMETAL_GPIO_H

// GPIOx_MODER (RM0444 §7.5.1)
#define GPIO_MODE_INPUT         0U
#define GPIO_MODE_OUTPUT        1U
#define GPIO_MODE_AF            2U
#define GPIO_MODE_ANALOG        3U

// GPIOx_OSPEEDR (RM0444 §7.5.3)
#define GPIO_SPEED_VERY_LOW     0U
#define GPIO_SPEED_LOW          1U
#define GPIO_SPEED_HIGH         2U
#define GPIO_SPEED_VERY_HIGH    3U

// GPIOx_PUPDR (RM0444 §7.5.4)
#define GPIO_PULL_NONE          0U
#define GPIO_PULL_UP            1U
#define GPIO_PULL_DOWN          2U

#endif // STM32_BAREMETAL_GPIO_H
