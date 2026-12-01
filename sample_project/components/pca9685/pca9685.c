/*
 * PCA9685 驱动实现。
 * 寄存器定义与频率公式见 NXP PCA9685 手册（shujushouce/PCA9685芯片手册.pdf）。
 */
#include <stdlib.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "pca9685.h"

static const char *TAG = "pca9685";

/* 寄存器地址 */
#define REG_MODE1         0x00
#define REG_MODE2         0x01
#define REG_LED0_ON_L     0x06   /* LEDn 基址，每通道 4 字节 (ON_L/ON_H/OFF_L/OFF_H) */
#define REG_ALL_LED_ON_L  0xFA
#define REG_PRESCALE      0xFE

/* MODE1 位 */
#define MODE1_RESTART 0x80
#define MODE1_AI      0x20   /* 地址自增：多字节连续写的关键 */
#define MODE1_SLEEP   0x10

/* MODE2 位 */
#define MODE2_OUTDRV  0x04   /* 0=开漏，1=推挽；驱动 MOS 门极用 1 */

#define OSC_HZ      25000000UL   /* 内部振荡器 25MHz */
#define PWM_COUNTS  4096

struct pca9685 {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint16_t addr;
};

static esp_err_t write_reg(pca9685_handle_t h, uint8_t reg, uint8_t val)
{
    uint8_t buf[2] = {reg, val};
    return i2c_master_transmit(h->dev, buf, sizeof(buf), 100);
}

static esp_err_t write_buf(pca9685_handle_t h, uint8_t reg, const uint8_t *data, size_t len)
{
    if (len + 1 > 128) return ESP_ERR_INVALID_SIZE;
    uint8_t buf[128];
    buf[0] = reg;
    memcpy(buf + 1, data, len);
    return i2c_master_transmit(h->dev, buf, len + 1, 100);
}

static esp_err_t read_reg(pca9685_handle_t h, uint8_t reg, uint8_t *val)
{
    return i2c_master_transmit_receive(h->dev, &reg, 1, val, 1, 100);
}

esp_err_t pca9685_init(const pca9685_config_t *cfg, pca9685_handle_t *out_handle)
{
    esp_err_t ret = ESP_OK;
    pca9685_handle_t h = NULL;

    ESP_GOTO_ON_FALSE(cfg && out_handle, ESP_ERR_INVALID_ARG, fail, TAG, "invalid args");
    ESP_GOTO_ON_FALSE(cfg->bus, ESP_ERR_INVALID_ARG, fail, TAG, "bus is NULL");

    h = calloc(1, sizeof(*h));
    ESP_GOTO_ON_FALSE(h, ESP_ERR_NO_MEM, fail, TAG, "no mem");

    h->bus = cfg->bus;
    h->addr = cfg->addr ? cfg->addr : PCA9685_DEFAULT_ADDR;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = h->addr,
        .scl_speed_hz = cfg->scl_speed_hz ? cfg->scl_speed_hz : 100000,
    };
    ESP_GOTO_ON_ERROR(i2c_master_bus_add_device(h->bus, &dev_cfg, &h->dev),
                      fail, TAG, "add device 0x%02X", h->addr);

    /* 推挽输出，可直接驱动逻辑电平 MOS 门极 */
    ESP_GOTO_ON_ERROR(write_reg(h, REG_MODE2, MODE2_OUTDRV), fail, TAG, "set MODE2");
    /* 使能地址自增（否则 4 字节的通道写会全写进同一个寄存器） */
    ESP_GOTO_ON_ERROR(write_reg(h, REG_MODE1, MODE1_AI), fail, TAG, "set MODE1 AI");
    /* 上电全关 */
    ESP_GOTO_ON_ERROR(pca9685_all_off(h), fail, TAG, "clear all");
    /* 默认 1kHz（LED 调光无频闪） */
    ESP_GOTO_ON_ERROR(pca9685_set_freq(h, 1000), fail, TAG, "set default freq");

    *out_handle = h;
    return ESP_OK;

fail:
    free(h);
    return ret;
}

esp_err_t pca9685_deinit(pca9685_handle_t h)
{
    if (!h) return ESP_OK;
    if (h->dev) i2c_master_bus_rm_device(h->dev);
    free(h);
    return ESP_OK;
}

esp_err_t pca9685_set_freq(pca9685_handle_t h, uint16_t freq_hz)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");

    if (freq_hz < 24) freq_hz = 24;
    if (freq_hz > 1526) freq_hz = 1526;

    /* prescale = round(OSC / (4096 * freq)) - 1，见手册 Equation 1 */
    uint32_t denom = (uint32_t)PWM_COUNTS * freq_hz;
    uint32_t prescale = (OSC_HZ + denom / 2) / denom - 1;
    if (prescale < 3) prescale = 3;        /* 硬件下限 3 */
    if (prescale > 255) prescale = 255;

    /* 写 PRE_SCALE 前必须先置 SLEEP，写完再唤醒并 RESTART，见手册 7.3.5 */
    uint8_t mode1 = 0;
    ESP_RETURN_ON_ERROR(read_reg(h, REG_MODE1, &mode1), TAG, "read MODE1");
    uint8_t new_mode1 = (mode1 & ~MODE1_RESTART) | MODE1_SLEEP;
    ESP_RETURN_ON_ERROR(write_reg(h, REG_MODE1, new_mode1), TAG, "sleep");
    ESP_RETURN_ON_ERROR(write_reg(h, REG_PRESCALE, (uint8_t)prescale), TAG, "prescale");
    ESP_RETURN_ON_ERROR(write_reg(h, REG_MODE1, mode1), TAG, "wake");
    vTaskDelay(pdMS_TO_TICKS(1));   /* 等振荡器稳定（≥500us） */
    ESP_RETURN_ON_ERROR(write_reg(h, REG_MODE1, mode1 | MODE1_RESTART), TAG, "restart");

    return ESP_OK;
}

esp_err_t pca9685_set_pwm(pca9685_handle_t h, uint8_t channel, uint16_t on, uint16_t off)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");
    ESP_RETURN_ON_FALSE(channel <= 15, ESP_ERR_INVALID_ARG, TAG, "bad channel %u", channel);

    uint8_t buf[4] = {
        on & 0xFF,  (on >> 8) & 0x0F,
        off & 0xFF, (off >> 8) & 0x0F,
    };
    return write_buf(h, REG_LED0_ON_L + 4 * channel, buf, sizeof(buf));
}

esp_err_t pca9685_set_duty(pca9685_handle_t h, uint8_t channel, uint16_t duty)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");
    if (duty == 0) return pca9685_set_full_off(h, channel);
    if (duty >= PWM_COUNTS) return pca9685_set_full_on(h, channel);
    return pca9685_set_pwm(h, channel, 0, duty);
}

esp_err_t pca9685_set_duty_percent(pca9685_handle_t h, uint8_t channel, float percent)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");
    if (percent < 0.0f) percent = 0.0f;
    if (percent > 100.0f) percent = 100.0f;
    uint16_t duty = (uint16_t)(percent / 100.0f * PWM_COUNTS);
    return pca9685_set_duty(h, channel, duty);
}

esp_err_t pca9685_set_full_on(pca9685_handle_t h, uint8_t channel)
{
    ESP_RETURN_ON_FALSE(h && channel <= 15, ESP_ERR_INVALID_ARG, TAG, "bad arg");
    uint8_t buf[4] = {0x00, 0x10, 0x00, 0x00};   /* ON_H bit4 = 1 → 全开 */
    return write_buf(h, REG_LED0_ON_L + 4 * channel, buf, sizeof(buf));
}

esp_err_t pca9685_set_full_off(pca9685_handle_t h, uint8_t channel)
{
    ESP_RETURN_ON_FALSE(h && channel <= 15, ESP_ERR_INVALID_ARG, TAG, "bad arg");
    uint8_t buf[4] = {0x00, 0x00, 0x00, 0x10};   /* OFF_H bit4 = 1 → 全关 */
    return write_buf(h, REG_LED0_ON_L + 4 * channel, buf, sizeof(buf));
}

esp_err_t pca9685_all_off(pca9685_handle_t h)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");
    uint8_t buf[4] = {0x00, 0x00, 0x00, 0x10};
    return write_buf(h, REG_ALL_LED_ON_L, buf, sizeof(buf));
}

esp_err_t pca9685_set_servo_us(pca9685_handle_t h, uint8_t channel, uint16_t us)
{
    ESP_RETURN_ON_FALSE(h, ESP_ERR_INVALID_ARG, TAG, "null handle");
    if (us < 500) us = 500;
    if (us > 2500) us = 2500;
    /* 50Hz 周期 20000us，占 4096 个计数 */
    uint16_t duty = (uint16_t)((uint32_t)us * PWM_COUNTS / 20000);
    return pca9685_set_duty(h, channel, duty);
}
