/*
 * webserver —— ESP32 本地 Web 管理界面（HTTP）
 *
 * 深模块：把 HTTP/HTML 细节全封装掉，只暴露"读状态 + 执行动作"两个回调。
 * 主程序负责实现这两个回调（它才是传感器/执行器的唯一 owner），
 * 本组件只负责把 HTTP 请求翻译成对回调的调用。
 *
 * 用法：
 *
 *     static const webserver_backend_t backend = {
 *         .read_state = my_read_state,
 *         .do_action  = my_do_action,
 *     };
 *     webserver_config_t cfg = { .port = 80, .backend = &backend };
 *     webserver_start(&cfg);
 *
 * 启动后浏览器打开 http://<ESP32-IP>/ 即可看到管理界面。
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 一次状态快照（主程序从自己的全局/硬件读出来填） */
typedef struct {
    float temp_c;        /* 空气温度 °C */
    float humidity_pct;  /* 空气湿度 % */
    int   soil_mv;       /* 土壤湿度原始读数 mV（越高越干） */
    float lux;           /* 光照 lx */
    bool  pump_on;       /* 泵是否在转 */
    bool  fan_on;        /* 风扇是否在转（PCA9685 CH1） */
    int   light_pct;     /* 补光灯**实际生效**的占空比 0..light_max_pct */
    int   light_max_pct; /* 硬件允许的上限（电源预算），前端用它设滑块 max */
    int   soil_thr_mv;   /* 浇水阈值 mV；0 = 未标定（自动浇水禁用） */
    int   soil_dry_mv;   /* 标定：空气/干土读数 */
    int   soil_wet_mv;   /* 标定：泡水读数 */
    /* —— 表达层（数字孪生用；映射的单点在主程序 plant_mood()）—— */
    int   mood_idx;      /* 表情枚举 0..5：0开心 1渴了 2热了 3冷了 4缺光 5闷了 */
    const char *mood;    /* 对应中文，OLED/微信/孪生共用 */
    bool  lux_valid;     /* 光照读数是否可信（BH1750 坏了就是 false，别当"天黑"） */
    /* —— 浇水状态 —— */
    const char *water_state; /* "待机" / "浇水进行中" / "渗透等待中" / "开机武装中" */
    int   water_ago_s;       /* 距上次浇水多少秒；-1 = 本次开机后还没浇过 */
    /* —— 昼夜节律（呼吸灯）—— */
    bool  light_auto;        /* 自动日光模式是否开启 */
    int   day_phase;         /* 0夜 1日出 2白天 3日落 */
    bool  clock_ok;          /* 时钟是否已同步（没同步时前端显示 --:--） */
    int   hour;              /* 0..23；-1 = 未同步 */
    int   minute;            /* 0..59；-1 = 未同步 */
    bool  net_ok;            /* 外网是否连通（AI/微信/巴法云 依赖它） */
    /* —— 浇水进度（网页画进度条 + 倒计时）—— */
    int   pump_left_s;       /* 还剩几秒；0 = 没在浇 */
    int   pump_total_s;      /* 本次浇水总时长 */
    bool  pot_empty;         /* true = 盆里没植物：自动浇水与 AI 决策全部暂停 */
} plant_snapshot_t;

/* 主程序提供的两个回调（+ 可选的摄像头快照） */
typedef struct {
    esp_err_t (*read_state)(plant_snapshot_t *out);
    /* action: "water"（value=秒）/ "light"（value=0..100，超上限会被限幅）/
     *         "fan"（value=0 关 / 1 开）/
     *         "cal_dry" / "cal_wet" / "cal_clear"（土壤标定，value 忽略） */
    esp_err_t (*do_action)(const char *action, int value);

    /* 可选：返回一帧 JPEG 给 GET /api/snapshot。
     * 两个都为 NULL 时该接口返回 503，前端会退化成"摄像头不可用"。
     * read_jpeg 借出的缓冲区必须在 give_back_jpeg 里归还（帧缓冲生命周期由主程序管）。 */
    esp_err_t (*read_jpeg)(const uint8_t **buf, size_t *len);
    void      (*give_back_jpeg)(void);

    /* 可选：把最近的 AI/动作事件拼成一个完整 JSON 对象（含 "net" 字段），
     * 返回写入长度。为 NULL 时 /api/ai 返回 503。 */
    size_t    (*read_ai_log)(char *buf, size_t cap);
} webserver_backend_t;

typedef struct {
    uint16_t port;                  /* 默认 80 */
    const webserver_backend_t *backend;
} webserver_config_t;

esp_err_t webserver_start(const webserver_config_t *cfg);

#ifdef __cplusplus
}
#endif
