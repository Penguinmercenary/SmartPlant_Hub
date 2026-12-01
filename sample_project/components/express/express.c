#include <stddef.h>
#include "express.h"

/* 阈值（表达层自己的口味，不参与控制决策） */
#define EXPRESS_HUM_STUFFY   80.0f   /* 湿度 ≥ 它且风扇没转 → 闷 */
#define EXPRESS_TEMP_HOT     30.0f
#define EXPRESS_TEMP_COLD    15.0f
#define EXPRESS_LUX_DARK    100.0f   /* lx 低于它且补光灯没开 → 缺光 */

express_mood_t express_mood(const express_input_t *in)
{
    if (!in) return EXPRESS_MOOD_HAPPY;

    /* ① 渴了：只有标定过才判（未标定时阈值=0，不能拿它当"干"） */
    if (in->soil_thr_mv > 0 && in->soil_mv > in->soil_thr_mv) {
        return EXPRESS_MOOD_THIRSTY;
    }

    /* ② 闷了：湿度高且没有通风 */
    if (in->hum_pct >= EXPRESS_HUM_STUFFY && !in->fan_on) {
        return EXPRESS_MOOD_STUFFY;
    }

    /* ③ 热了 / 冷了 */
    if (in->temp_c > EXPRESS_TEMP_HOT)  return EXPRESS_MOOD_HOT;
    if (in->temp_c < EXPRESS_TEMP_COLD) return EXPRESS_MOOD_COLD;

    /* ④ 缺光：**必须 lux_valid**，否则 BH1750 坏了会永远显示"天黑"。
     * 补光灯开着就说明人是故意给光的，也不算缺光。 */
    if (in->lux_valid && in->lux < EXPRESS_LUX_DARK && in->light_pct == 0) {
        return EXPRESS_MOOD_DARK;
    }

    return EXPRESS_MOOD_HAPPY;
}

const char *express_mood_text(express_mood_t m)
{
    switch (m) {
    case EXPRESS_MOOD_THIRSTY: return "渴了";
    case EXPRESS_MOOD_HOT:     return "热了";
    case EXPRESS_MOOD_COLD:    return "冷了";
    case EXPRESS_MOOD_DARK:    return "缺光";
    case EXPRESS_MOOD_STUFFY:  return "闷了";
    case EXPRESS_MOOD_HAPPY:
    default:                   return "开心";
    }
}
