/*
 * BH1750 驱动实现。
 * 命令与换算见数据手册 shujushouce/YX57286-GY302模块-190518/数据手册/BH1750FVI.pdf。
 */
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_check.h"
#include "bh1750.h"

static const char *TAG = "bh1750";

/* 命令（数据手册 Command Table） */
#define BH1750_CMD_POWER_ON    0x01
#define BH1750_CMD_CONT_H_RES  0x10   /* 连续高分辨率模式：1 lx，测量 ~120-180ms */

struct bh1750 {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint16_t addr;
};

float bh1750_raw_to_lux(uint16_t raw)
{
    return (float)raw / 1.2f;
}

static esp_err_t write_cmd(bh1750_handle_t h, uint8_t cmd)
{
    return i2c_master_transmit(h->dev, &cmd, 1, 100);
}

esp_err_t bh1750_init(const bh1750_config_t *cfg, bh1750_handle_t *out_handle)
{
    esp_err_t ret = ESP_OK;
    bh1750_handle_t h = NULL;

    ESP_GOTO_ON_FALSE(cfg && out_handle, ESP_ERR_INVALID_ARG, fail, TAG, "invalid args");
    ESP_GOTO_ON_FALSE(cfg->bus, ESP_ERR_INVALID_ARG, fail, TAG, "bus is NULL");

    h = calloc(1, sizeof(*h));
    ESP_GOTO_ON_FALSE(h, ESP_ERR_NO_MEM, fail, TAG, "no mem");

    h->bus = cfg->bus;
    h->addr = cfg->addr ? cfg->addr : BH1750_DEFAULT_ADDR;

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = h->addr,
        .scl_speed_hz = cfg->scl_speed_hz ? cfg->scl_speed_hz : 100000,
    };
    ESP_GOTO_ON_ERROR(i2c_master_bus_add_device(h->bus, &dev_cfg, &h->dev),
                      fail, TAG, "add device 0x%02X", h->addr);

    /* 上电 → 连续高分辨率模式 → 等首次测量完成（最大 180ms，取 200ms 留余量） */
    ESP_GOTO_ON_ERROR(write_cmd(h, BH1750_CMD_POWER_ON), fail, TAG, "power on");
    ESP_GOTO_ON_ERROR(write_cmd(h, BH1750_CMD_CONT_H_RES), fail, TAG, "cont h-res mode");
    vTaskDelay(pdMS_TO_TICKS(200));

    *out_handle = h;
    return ESP_OK;

fail:
    free(h);
    return ret;
}

esp_err_t bh1750_deinit(bh1750_handle_t h)
{
    if (!h) return ESP_OK;
    if (h->dev) i2c_master_bus_rm_device(h->dev);
    free(h);
    return ESP_OK;
}

esp_err_t bh1750_read_lux(bh1750_handle_t h, float *lux)
{
    ESP_RETURN_ON_FALSE(h && lux, ESP_ERR_INVALID_ARG, TAG, "null arg");

    uint8_t data[2] = {0};
    ESP_RETURN_ON_ERROR(i2c_master_receive(h->dev, data, 2, 100), TAG, "read");
    uint16_t raw = ((uint16_t)data[0] << 8) | data[1];
    *lux = bh1750_raw_to_lux(raw);
    return ESP_OK;
}
