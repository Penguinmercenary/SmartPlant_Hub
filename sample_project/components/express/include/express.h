/*
 * express —— 表达层的纯逻辑（按 ARCHITECTURE §5.2 的 express/ 分层）
 *
 * 这里只做一件事：把 plant_state 的读数映射成**表情枚举**。
 * 不碰硬件、不打日志、不 include 任何 esp_* 头 —— 所以能在 PC 上跑 host test。
 * OLED / 微信 / Web 数字孪生三处共用这一张表，各自不许再写一套判断。
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    EXPRESS_MOOD_HAPPY = 0,
    EXPRESS_MOOD_THIRSTY,   /* 土壤干 */
    EXPRESS_MOOD_HOT,
    EXPRESS_MOOD_COLD,
    EXPRESS_MOOD_DARK,      /* 光照不足（且光照读数可信、补光灯没开） */
    EXPRESS_MOOD_STUFFY,    /* 湿度高又不通风 */
    EXPRESS_MOOD_COUNT
} express_mood_t;

/* 决策所需的最小读数集（全是"值"，不含句柄，方便测试） */
typedef struct {
    float temp_c;
    float hum_pct;
    float lux;
    int   soil_mv;
    int   soil_thr_mv;   /* 0 = 未标定 → 不做"渴了"判断 */
    int   light_pct;     /* 补光灯当前亮度 */
    bool  lux_valid;     /* BH1750 读数是否可信；坏了必须为 false */
    bool  fan_on;
} express_input_t;

/**
 * 表情映射。优先级：渴了 > 闷了 > 热了 > 冷了 > 缺光 > 开心。
 * @return express_mood_t（永远是 0..EXPRESS_MOOD_COUNT-1）
 */
express_mood_t express_mood(const express_input_t *in);

/** 枚举 → 中文（"开心"/"渴了"...），OLED/微信/孪生共用。 */
const char *express_mood_text(express_mood_t m);

#ifdef __cplusplus
}
#endif
