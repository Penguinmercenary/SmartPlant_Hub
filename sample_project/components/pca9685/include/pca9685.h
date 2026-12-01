/*
 * PCA9685 —— 16 通道 12 位 PWM/LED 驱动（I2C）
 *
 * 用于驱动风扇、LED 灯带（PWM 调光）、舵机等。功率器件请经 MOS 模块切换，
 * PCA9685 输出只提供逻辑电平（推挽，≤25mA）。
 *
 * 用法示例：
 *
 *     pca9685_handle_t pwm;
 *     pca9685_config_t cfg = PCA9685_DEFAULT_CONFIG(bus_handle);
 *     pca9685_init(&cfg, &pwm);
 *
 *     pca9685_set_freq(pwm, 1000);             // LED 调光用 1kHz（无频闪）
 *     pca9685_set_duty_percent(pwm, 1, 50.0f); // 通道 1 输出 50%
 *
 *     pca9685_set_freq(pwm, 50);               // 舵机用 50Hz
 *     pca9685_set_servo_us(pwm, 4, 1500);      // 通道 4 舵机居中（1.5ms）
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define PCA9685_DEFAULT_ADDR 0x40   /* A0-A5 全 0 */

typedef struct pca9685 *pca9685_handle_t;

typedef struct {
    i2c_master_bus_handle_t bus;   /* 已初始化的 I2C 总线句柄 */
    uint16_t addr;                 /* 从机地址，默认 0x40 */
    uint32_t scl_speed_hz;         /* 建议 100000 */
} pca9685_config_t;

#define PCA9685_DEFAULT_CONFIG(bus_handle) \
    { .bus = (bus_handle), .addr = PCA9685_DEFAULT_ADDR, .scl_speed_hz = 100000 }

/**
 * 初始化：向总线注册设备、配成推挽输出、全关、默认 1kHz。
 */
esp_err_t pca9685_init(const pca9685_config_t *cfg, pca9685_handle_t *out_handle);

esp_err_t pca9685_deinit(pca9685_handle_t handle);

/**
 * 设置 PWM 频率（所有 16 通道共享同一频率）。
 * 范围 [24, 1526] Hz；写 PRE_SCALE 前内部会自动置/清 SLEEP。
 */
esp_err_t pca9685_set_freq(pca9685_handle_t handle, uint16_t freq_hz);

/**
 * 原始 PWM：on/off 计数值，各 12 位（0..4095）。
 */
esp_err_t pca9685_set_pwm(pca9685_handle_t handle, uint8_t channel, uint16_t on, uint16_t off);

/**
 * 占空比：duty 0..4095（0=关，4095≈全开，≥4096=全开）。
 */
esp_err_t pca9685_set_duty(pca9685_handle_t handle, uint8_t channel, uint16_t duty);

/**
 * 占空比百分比 0.0..100.0。
 */
esp_err_t pca9685_set_duty_percent(pca9685_handle_t handle, uint8_t channel, float percent);

esp_err_t pca9685_set_full_on(pca9685_handle_t handle, uint8_t channel);
esp_err_t pca9685_set_full_off(pca9685_handle_t handle, uint8_t channel);

/**
 * 一键全关（ALL_LED 寄存器）。
 */
esp_err_t pca9685_all_off(pca9685_handle_t handle);

/**
 * 舵机：需先把频率设为 50Hz（pca9685_set_freq(handle, 50)）。
 * us 范围 500..2500（对应 0.5ms..2.5ms 脉宽）。
 */
esp_err_t pca9685_set_servo_us(pca9685_handle_t handle, uint8_t channel, uint16_t us);

#ifdef __cplusplus
}
#endif
