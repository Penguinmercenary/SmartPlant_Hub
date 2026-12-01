/*
 * care_env —— 环境控制器的**纯逻辑**（无任何 ESP-IDF 依赖）
 *
 * 两件事：给「当前执行器状态 + 温度 + 湿度」，
 *   ① 算出风扇该开还是关（降湿 / 降温 / 通风）
 *   ② 算出喷淋该开还是关（加湿）
 * 不碰 GPIO、不碰 I2C、不打日志 —— 所以能在 PC 上用 host test 跑遍边界。
 *
 * 执行仍由主程序经 set_fan() / 喷淋服务完成（执行器单一 owner 不变）。
 *
 * 优先级（ARCHITECTURE §4）：防霉通风 > 温度 > VPD > 加湿。
 *
 * 关键不变量：**风扇在转时绝不喷淋**。通风本来就是在降湿，一边抽一边喷
 * 等于自己打自己，水全被抽走还降不下温。这条由 fan_on 参数强制，
 * host test 里有针对「全域扫描」的验证（test_mist_invariant）。
 */
#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/* 策略阈值。先用一组默认值；以后可以随 care_plan 从 NVS 读出来覆盖。 */
typedef struct {
    float temp_min_c;    /* 低于它：关风扇保温 */
    float temp_max_c;    /* 高于它 + 迟滞：开风扇降温 */
    float temp_hyst_c;
    float vpd_min;       /* 低于它 − 迟滞：太潮，开风扇降湿 */
    float vpd_hyst;
    float hum_mold_on;   /* 湿度 ≥ 它：强制通风（防霉，最高优先级） */
    float hum_mold_off;  /* 降到它以下才允许解除（迟滞） */

    /* ——— 加湿（喷淋）———
     * 大腔体热容量大、雾扩散慢，别用 PID 死追一个 RH 值：会必然过冲。
     * 用「下界 + 迟滞」分级控制：
     *   rh < rh_min            → 开始加湿
     *   rh < rh_min + hyst     → 继续（迟滞，免得一喷一停地抖）
     *   否则                   → 停，等它自己回落 */
    float rh_min;        /* 低于它开始加湿 */
    float rh_min_hyst;   /* 迟滞宽度 */
} env_config_t;

#define ENV_CONFIG_DEFAULT { 18.0f, 28.0f, 1.0f, 0.80f, 0.10f, 80.0f, 75.0f, 58.0f, 10.0f }

/* 决策原因（给日志/孪生显示用；也方便测试断言） */
typedef enum {
    ENV_REASON_NONE = 0,
    ENV_REASON_MOLD_HIGH,   /* 湿度到阈值，开（防霉） */
    ENV_REASON_MOLD_HOLD,   /* 防霉迟滞保持 */
    ENV_REASON_TEMP_HIGH,   /* 温度高，开（降温） */
    ENV_REASON_TEMP_LOW,    /* 温度低，关（保温） */
    ENV_REASON_VPD_LOW,     /* 空气太潮，开（降湿） */
    ENV_REASON_VPD_HOLD,    /* 降湿迟滞保持 */

    /* ——— 加湿（喷淋）——— */
    ENV_REASON_MIST_DRY,           /* 空气偏干 → 开喷淋 */
    ENV_REASON_MIST_HOLD,          /* 加湿迟滞保持 */
    ENV_REASON_MIST_BLOCKED_FAN,   /* 正在通风（降湿），不喷 */
    ENV_REASON_MIST_BLOCKED_WET,   /* 已经够湿/太湿，不喷 */
    ENV_REASON_MIST_BLOCKED_COLD,  /* 温度过低，雾化蒸发还会再降温，不喷 */
} env_reason_t;

/**
 * 饱和水汽压差（kPa）。
 * VPD = 0.6108 × e^(17.27T/(T+237.3)) × (1 − RH/100)
 * RH 会被夹到 [0,100]。
 */
float care_vpd_kpa(float temp_c, float rh_pct);

/** 原因枚举 → 可读字符串（中文，直接用进日志）。 */
const char *care_env_reason_str(env_reason_t r);

/**
 * 决策：给定「当前风扇状态 + 温湿度」，返回应该的状态。
 * @param fan_now 当前风扇是否在转（用于迟滞：避免每 2 秒抖一次）
 * @param reason  输出原因，可为 NULL
 */
bool care_env_decide_fan(const env_config_t *cfg, bool fan_now,
                         float temp_c, float rh_pct, env_reason_t *reason);

/**
 * 决策：是否应该喷淋（加湿）。
 *
 * ⚠️ 不变量：**fan_on == true 时永远返回 false**。调用方必须把
 *    care_env_decide_fan() 的结果原样传进来，不要自己猜风扇状态。
 *
 * 本函数只管「要不要喷」，不管「喷多久」。脉冲时长 / 冷却期 / 每日配额
 * 是喷淋服务（带时间）的职责 —— 时不变的东西才放进纯逻辑。
 *
 * @param mist_now 当前是否正在喷（迟滞用）
 * @param fan_on   风扇当前（或本轮即将生效）的状态
 * @param reason   输出原因，可为 NULL
 */
bool care_env_decide_mist(const env_config_t *cfg, bool mist_now, bool fan_on,
                          float temp_c, float rh_pct, env_reason_t *reason);

#ifdef __cplusplus
}
#endif
