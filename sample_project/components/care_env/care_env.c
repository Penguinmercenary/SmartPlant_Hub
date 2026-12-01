#include <math.h>
#include "care_env.h"

float care_vpd_kpa(float temp_c, float rh_pct)
{
    if (rh_pct < 0.0f) rh_pct = 0.0f;
    if (rh_pct > 100.0f) rh_pct = 100.0f;

    float es = 0.6108f * expf(17.27f * temp_c / (temp_c + 237.3f));
    return es * (1.0f - rh_pct / 100.0f);
}

const char *care_env_reason_str(env_reason_t r)
{
    switch (r) {
    case ENV_REASON_MOLD_HIGH: return "防霉通风(湿度到阈值)";
    case ENV_REASON_MOLD_HOLD: return "防霉通风(迟滞保持)";
    case ENV_REASON_TEMP_HIGH: return "降温(温度高)";
    case ENV_REASON_TEMP_LOW:  return "保温(温度低)";
    case ENV_REASON_VPD_LOW:   return "降湿(VPD偏低)";
    case ENV_REASON_VPD_HOLD:  return "降湿(迟滞保持)";
    case ENV_REASON_MIST_DRY:           return "加湿(空气偏干)";
    case ENV_REASON_MIST_HOLD:          return "加湿(迟滞保持)";
    case ENV_REASON_MIST_BLOCKED_FAN:   return "不喷(正在通风)";
    case ENV_REASON_MIST_BLOCKED_WET:   return "不喷(已经够湿)";
    case ENV_REASON_MIST_BLOCKED_COLD:  return "不喷(温度过低)";
    case ENV_REASON_NONE:
    default:                   return "无需求";
    }
}

bool care_env_decide_fan(const env_config_t *cfg, bool fan_now,
                         float temp_c, float rh_pct, env_reason_t *reason)
{
    env_reason_t why = ENV_REASON_NONE;
    bool ret;

    if (!cfg) {
        if (reason) *reason = ENV_REASON_NONE;
        return fan_now;      /* 没配置就保持现状，不要乱动执行器 */
    }

    float vpd = care_vpd_kpa(temp_c, rh_pct);

    /* ① 防霉通风：最高优先级。升到 hum_mold_on 就开；已经在转的，
     *    要等湿度掉到 hum_mold_off 以下才允许解除。 */
    if (rh_pct >= cfg->hum_mold_on) {
        why = ENV_REASON_MOLD_HIGH;
        ret = true;
    } else if (fan_now && rh_pct >= cfg->hum_mold_off) {
        why = ENV_REASON_MOLD_HOLD;
        ret = true;
    }
    /* ② 温度：太热吹风降温，太冷不吹保温 */
    else if (temp_c > cfg->temp_max_c + cfg->temp_hyst_c) {
        why = ENV_REASON_TEMP_HIGH;
        ret = true;
    } else if (temp_c < cfg->temp_min_c) {
        why = ENV_REASON_TEMP_LOW;
        ret = false;
    }
    /* ③ VPD：空气太潮（VPD 低）→ 通风降湿；偏干则不动（吹风只会更干） */
    else if (vpd < cfg->vpd_min - cfg->vpd_hyst) {
        why = ENV_REASON_VPD_LOW;
        ret = true;
    } else if (fan_now && vpd < cfg->vpd_min + cfg->vpd_hyst) {
        why = ENV_REASON_VPD_HOLD;
        ret = true;
    } else {
        why = ENV_REASON_NONE;
        ret = false;
    }

    if (reason) *reason = why;
    return ret;
}

bool care_env_decide_mist(const env_config_t *cfg, bool mist_now, bool fan_on,
                          float temp_c, float rh_pct, env_reason_t *reason)
{
    env_reason_t why = ENV_REASON_NONE;
    bool ret;

    if (!cfg) {
        /* 没配置就保持现状；但"通风时不喷"这条不变量优先，哪怕没配置也成立 */
        if (fan_on) {
            if (reason) *reason = ENV_REASON_MIST_BLOCKED_FAN;
            return false;
        }
        if (reason) *reason = ENV_REASON_NONE;
        return mist_now;
    }

    /* ① 正在通风：绝不喷。抽风本来就在降湿，喷了只会把水白白抽出去。
     *    这条排在最前，因为它压过"空气偏干"—— 干的时候优先靠关风扇。 */
    if (fan_on) {
        why = ENV_REASON_MIST_BLOCKED_FAN;
        ret = false;
    }
    /* ② 已经太湿（到防霉阈值）：这是风扇的活，不是加湿的活 */
    else if (rh_pct >= cfg->hum_mold_on) {
        why = ENV_REASON_MIST_BLOCKED_WET;
        ret = false;
    }
    /* ③ 太冷：雾化蒸发会吸热，越喷越冷。冷天该开加热膜，不是喷水 */
    else if (temp_c < cfg->temp_min_c) {
        why = ENV_REASON_MIST_BLOCKED_COLD;
        ret = false;
    }
    /* ④ 空气偏干：开加湿 */
    else if (rh_pct < cfg->rh_min) {
        why = ENV_REASON_MIST_DRY;
        ret = true;
    }
    /* ⑤ 迟滞：已经喷着的，要加到 rh_min + hyst 才停（大腔体扩散慢，不能一到位就停） */
    else if (mist_now && rh_pct < cfg->rh_min + cfg->rh_min_hyst) {
        why = ENV_REASON_MIST_HOLD;
        ret = true;
    }
    else {
        why = ENV_REASON_NONE;
        ret = false;
    }

    if (reason) *reason = why;
    return ret;
}
