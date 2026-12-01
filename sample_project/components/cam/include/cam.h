/*
 * cam —— OV3660 摄像头（esp32-camera 封装）
 *
 * 深模块：对外只暴露「启动 / 取一帧 JPEG / 归还」几个动作，
 * esp_camera 的 fb 生命周期、引脚表、sensor 探测全封装在里面。
 *
 * 依赖：components/cam/idf_component.yml 里的 espressif/esp32-camera
 *      以及 sdkconfig 里 CONFIG_SPIRAM=y（帧缓冲放 PSRAM）。
 *
 * ⚠️ 符号统一加 `plant_` 前缀：esp32-camera 驱动自己导出了 `cam_start()`
 *    （driver/cam_hal.c:713），不加前缀会在链接期报 multiple definition。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 初始化摄像头（XCLK、SCCB、DMA、传感器探测）。
 * 失败不致命：主程序应记一条警告并继续运行，其余功能不受影响。
 * 返回 ESP_ERR_NOT_SUPPORTED 表示 PSRAM 没开。
 */
esp_err_t plant_cam_start(void);

/** 摄像头是否已就绪（plant_cam_start 成功过）。 */
bool plant_cam_ready(void);

/**
 * 取一帧 JPEG。成功时 *jpg 指向 PSRAM 里的缓冲区、*len 是字节数。
 * ⚠️ 用完必须调 plant_cam_give_back()，否则帧缓冲会被占死、下次取不到。
 */
esp_err_t plant_cam_grab(const uint8_t **jpg, size_t *len);

/** 归还上一帧。 */
void plant_cam_give_back(void);

/** 自检：取一帧、打印字节数、归还。用于 bring-up 时验证出图。 */
esp_err_t plant_cam_selftest(void);

/** 当前分辨率（给 Web/日志用），如 "320x240"。 */
const char *plant_cam_framesize_str(void);

#ifdef __cplusplus
}
#endif
