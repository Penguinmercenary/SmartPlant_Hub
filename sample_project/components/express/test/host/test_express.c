/*
 * host test —— 表情映射纯逻辑（PC 上直接跑，不需要板子）
 *
 *   gcc -std=c99 -Wall -Wextra -I components/express/include `
 *       components/express/express.c `
 *       components/express/test/host/test_express.c `
 *       -o _expresstest.exe
 *   .\_expresstest.exe
 *
 * 重点锁住两件事：
 *   1) BH1750 坏了（lux_valid=false）时**绝不能**判"缺光"；
 *   2) 土壤未标定（thr=0）时**绝不能**判"渴了"。
 * 这两条都是会让 OLED/孪生长期显示错误表情的真坑。
 */
#include <stdio.h>
#include <string.h>
#include "express.h"

static int fails = 0, checks = 0;

static void expect(const express_input_t *in, express_mood_t want, const char *name)
{
    checks++;
    express_mood_t got = express_mood(in);
    if (got == want) {
        printf("  PASS  %-42s -> %s\n", name, express_mood_text(got));
    } else {
        fails++;
        printf("  FAIL  %-42s  want %s, got %s\n", name,
               express_mood_text(want), express_mood_text(got));
    }
}

/* 一个"一切都正常"的基线：22°C / 50% / 光照够 / 土壤湿度正常 / 灯关 / 风扇关 */
static express_input_t base(void)
{
    express_input_t i = {
        .temp_c = 22.0f, .hum_pct = 50.0f, .lux = 5000.0f,
        .soil_mv = 900, .soil_thr_mv = 1700, .light_pct = 0,
        .lux_valid = true, .fan_on = false,
    };
    return i;
}

int main(void)
{
    printf("=== express mood host test ===\n");
    express_input_t i;

    printf("[基线]\n");
    i = base(); expect(&i, EXPRESS_MOOD_HAPPY, "22C/50%/光照足/土湿 → 开心");

    printf("[渴了]\n");
    i = base(); i.soil_mv = 1800;                  /* > 阈值 1700 */
    expect(&i, EXPRESS_MOOD_THIRSTY, "土壤 1800 > 阈值 1700");

    i = base(); i.soil_thr_mv = 0; i.soil_mv = 3900;
    expect(&i, EXPRESS_MOOD_HAPPY, "未标定(thr=0) → 不判渴了 ★");

    i = base(); i.soil_mv = 1700;                  /* 等于阈值不算超 */
    expect(&i, EXPRESS_MOOD_HAPPY, "土壤正好等于阈值 → 不判渴了");

    printf("[闷了]\n");
    i = base(); i.hum_pct = 85.0f;
    expect(&i, EXPRESS_MOOD_STUFFY, "湿度 85 且风扇没转 → 闷了");

    i = base(); i.hum_pct = 85.0f; i.fan_on = true;
    expect(&i, EXPRESS_MOOD_HAPPY, "湿度 85 但风扇在通风 → 不闷");

    i = base(); i.hum_pct = 80.0f;
    expect(&i, EXPRESS_MOOD_STUFFY, "湿度正好 80（含边界）→ 闷了");

    printf("[热了 / 冷了]\n");
    i = base(); i.temp_c = 31.0f;
    expect(&i, EXPRESS_MOOD_HOT, "31C → 热了");
    i = base(); i.temp_c = 30.0f;
    expect(&i, EXPRESS_MOOD_HAPPY, "正好 30C（不算超）→ 开心");
    i = base(); i.temp_c = 14.0f;
    expect(&i, EXPRESS_MOOD_COLD, "14C → 冷了");
    i = base(); i.temp_c = 15.0f;
    expect(&i, EXPRESS_MOOD_HAPPY, "正好 15C（不算低）→ 开心");

    printf("[缺光]\n");
    i = base(); i.lux = 20.0f;
    expect(&i, EXPRESS_MOOD_DARK, "20lx 且灯关 → 缺光");
    i = base(); i.lux = 20.0f; i.lux_valid = false;
    expect(&i, EXPRESS_MOOD_HAPPY, "20lx 但传感器不可信 → 开心 ★");
    i = base(); i.lux = 20.0f; i.light_pct = 40;
    expect(&i, EXPRESS_MOOD_HAPPY, "20lx 但补光灯开着 → 不缺光");

    printf("[优先级]\n");
    i = base(); i.soil_mv = 1800; i.hum_pct = 85.0f; i.temp_c = 35.0f;
    expect(&i, EXPRESS_MOOD_THIRSTY, "又渴又闷又热 → 渴了优先");
    i = base(); i.hum_pct = 85.0f; i.temp_c = 35.0f;
    expect(&i, EXPRESS_MOOD_STUFFY, "又闷又热 → 闷了优先");
    i = base(); i.temp_c = 35.0f; i.lux = 10.0f;
    expect(&i, EXPRESS_MOOD_HOT, "又热又暗 → 热了优先");

    printf("[健壮性]\n");
    checks++;
    if (express_mood(NULL) == EXPRESS_MOOD_HAPPY) printf("  PASS  NULL 输入不崩\n");
    else { fails++; printf("  FAIL  NULL 输入\n"); }

    checks++;
    const char *t = express_mood_text((express_mood_t)99);
    if (t && strcmp(t, "开心") == 0) printf("  PASS  越界枚举回落开心\n");
    else { fails++; printf("  FAIL  越界枚举\n"); }

    printf("\n%d 项检查，%d 个失败\n", checks, fails);
    return fails == 0 ? 0 : 1;
}
