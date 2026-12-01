/*
 * BH1750 —— 数字光照传感器（I2C）
 *
 * GY-302 模块封装了 BH1750FVI + 3.3V LDO + 电平转换。
 * 供电 VCC 建议接 5V（板载 LDO 降到 3.3V），SCL/SDA 走 3.3V。
 * 接 3.3V 时经 LDO 掉到 ~2.9V，处在临界值，会时灵时不灵。
 *
 * 地址由模块 ADDR 脚决定：
 *   ADDR 悬空 / 接 GND → 0x23（默认）
 *   ADDR 接 VCC        → 0x5C
 *
 * 用法：
 *
 *     bh1750_handle_t lux;
 *     bh1750_config_t cfg = BH1750_DEFAULT_CONFIG(bus_handle);
 *     bh1750_init(&cfg, &lux);
 *
 *     float lx;
 *     bh1750_read_lux(lux, &lx);
 */
#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

#define BH1750_DEFAULT_ADDR 0x23   /* ADDR 脚接地/悬空 */

typedef struct bh1750 *bh1750_handle_t;

typedef struct {
    i2c_master_bus_handle_t bus;   /* 已初始化的 I2C 总线句柄 */
    uint16_t addr;                 /* 从机地址，默认 0x23（ADDR 拉高则 0x5C） */
    uint32_t scl_speed_hz;         /* 建议 100000 */
} bh1750_config_t;

#define BH1750_DEFAULT_CONFIG(bus_handle) \
    { .bus = (bus_handle), .addr = BH1750_DEFAULT_ADDR, .scl_speed_hz = 100000 }

/**
 * 连续高分辨率模式下的原始读数 → 照度(lux)。
 * 分辨率 1 lx，换算见数据手册：lx = raw / 1.2。
 * 抽成纯函数便于 host test（这是最容易写错系数的地方）。
 */
float bh1750_raw_to_lux(uint16_t raw);

/**
 * 初始化：注册设备、上电、进入连续高分辨率模式、等首次测量完成。
 */
esp_err_t bh1750_init(const bh1750_config_t *cfg, bh1750_handle_t *out_handle);

esp_err_t bh1750_deinit(bh1750_handle_t handle);

/**
 * 读当前照度(lux)。连续模式每 ~120-180ms 自动刷新，本函数只读最新值，
 * 不阻塞（无测量等待），可安全地在主循环里轮询。
 */
esp_err_t bh1750_read_lux(bh1750_handle_t handle, float *lux);

#ifdef __cplusplus
}
#endif
