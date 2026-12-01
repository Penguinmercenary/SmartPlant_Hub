/*
 * host test —— 环境控制器纯逻辑（不需要 ESP32，PC 上直接跑）
 *
 * 编译（PowerShell，用 w64devkit 的 gcc）：
 *   gcc -std=c99 -Wall -Wextra -I components/care_env/include `
 *       components/care_env/care_env.c `
 *       components/care_env/test/host/test_care_env.c `
 *       -lm -o _envtest.exe
 *   .\_envtest.exe
 *
 * 这里故意不用 Unity，为的是脱离 ESP-IDF 的 host test 框架、一条 gcc 命令就能跑；
 * 等 P2 重构时再迁到 Unity 惯例。
 *
 * ⚠️ 教训：不要把 care_env_decide_fan(...,&r) 和 care_env_reason_str(r) 写在同一个
 *    函数调用的参数列表里 —— C 的参数求值顺序未定义，r 可能被先读成垃圾。
 *    所以下面统一走 expect_fan() 辅助函数，先求值再断言。
 */
#include <stdio.h>
#include <math.h>
#include "care_env.h"

static int fails = 0;
static int checks = 0;

static void ok(int cond, const char *name, const char *detail)
{
    checks++;
    if (cond) {
        printf("  PASS  %s\n", name);
    } else {
        fails++;
        printf("  FAIL  %s   %s\n", name, detail ? detail : "");
    }
}

/* 顺序安全的断言：先跑决策，再比较，最后打印真实原因 */
static void expect_fan(const env_config_t *cfg, bool fan_now, float t, float rh,
                       bool want, const char *name)
{
    env_reason_t r = ENV_REASON_NONE;
    bool got = care_env_decide_fan(cfg, fan_now, t, rh, &r);
    char buf[160];
    snprintf(buf, sizeof(buf), "got %s（%s）", got ? "开" : "关",
             care_env_reason_str(r));
    ok(got == want, name, buf);
}

static void expect_reason(const env_config_t *cfg, bool fan_now, float t, float rh,
                          env_reason_t want, const char *name)
{
    env_reason_t r = ENV_REASON_NONE;
    care_env_decide_fan(cfg, fan_now, t, rh, &r);
    char buf[160];
    snprintf(buf, sizeof(buf), "got %s", care_env_reason_str(r));
    ok(r == want, name, buf);
}

static void test_vpd(void)
{
    printf("[VPD 公式]\n");
    char buf[128];
    float v;

    /* 参考值（FAO-56 饱和水汽压公式手算） */
    v = care_vpd_kpa(20.0f, 50.0f);
    snprintf(buf, sizeof(buf), "got %.3f want 1.169±0.02", v);
    ok(fabsf(v - 1.169f) <= 0.02f, "20C/50% = 1.169 kPa", buf);

    v = care_vpd_kpa(25.0f, 100.0f);
    snprintf(buf, sizeof(buf), "got %.3f want 0", v);
    ok(fabsf(v) <= 0.001f, "25C/100% = 0 kPa（饱和）", buf);

    v = care_vpd_kpa(22.9f, 31.0f);
    snprintf(buf, sizeof(buf), "got %.3f want 1.926±0.03", v);
    ok(fabsf(v - 1.926f) <= 0.03f, "22.9C/31% = 1.926 kPa（偏干，实际房间）", buf);

    ok(care_vpd_kpa(30.0f, 50.0f) > care_vpd_kpa(20.0f, 50.0f),
       "同湿度下温度越高 VPD 越大", NULL);
    ok(fabsf(care_vpd_kpa(20.0f, 120.0f)) <= 0.001f, "RH>100 被夹到饱和", NULL);
    ok(fabsf(care_vpd_kpa(20.0f, -20.0f) - 2.338f) <= 0.02f, "RH<0 被夹到 0（=es）", NULL);
}

static void test_priority(void)
{
    printf("[优先级：防霉 > 温度 > VPD]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;

    /* 很冷(10°C)但湿度 85% → 防霉优先，必须开 */
    expect_fan(&cfg, false, 10.0f, 85.0f, true,  "10C/85% → 开（防霉压过保温）");
    expect_reason(&cfg, false, 10.0f, 85.0f, ENV_REASON_MOLD_HIGH,
                  "  原因 = 防霉(湿度到阈值)");

    /* 很冷且不潮 → 关风扇保温 */
    expect_fan(&cfg, true, 10.0f, 50.0f, false, "10C/50% → 关（保温）");
    expect_reason(&cfg, true, 10.0f, 50.0f, ENV_REASON_TEMP_LOW,
                  "  原因 = 保温");

    /* 很热 → 开风扇降温（即便空气很干也不该靠吹风，但温度优先级更高） */
    expect_fan(&cfg, false, 35.0f, 50.0f, true, "35C/50% → 开（降温）");
    expect_reason(&cfg, false, 35.0f, 50.0f, ENV_REASON_TEMP_HIGH,
                  "  原因 = 降温");

    /* 28°C 正好在上界内（触发线是 28+1）→ 不因温度开 */
    expect_fan(&cfg, false, 28.0f, 50.0f, false, "28C/50% → 关（未超 29C）");
}

static void test_hysteresis(void)
{
    printf("[迟滞：不抖]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;

    /* 80% 是防霉开阀值：>= 就开 */
    expect_fan(&cfg, false, 22.0f, 80.0f, true, "22C/80% 没在转 → 开（到防霉阈值）");
    expect_reason(&cfg, false, 22.0f, 80.0f, ENV_REASON_MOLD_HIGH, "  原因 = 防霉");

    /* 已经在转：77% 还没掉到 75 以下 → 继续转（防霉迟滞保持） */
    expect_fan(&cfg, true, 22.0f, 77.0f, true, "22C/77% 正在转 → 保持");
    expect_reason(&cfg, true, 22.0f, 77.0f, ENV_REASON_MOLD_HOLD, "  原因 = 防霉迟滞");

    /* 本来没转、但 77% 时 VPD 只有 0.61 → 仍应按"太潮"启动（不是防霉分支） */
    expect_fan(&cfg, false, 22.0f, 77.0f, true, "22C/77% 没在转 → 开（VPD 太低=太潮）");
    expect_reason(&cfg, false, 22.0f, 77.0f, ENV_REASON_VPD_LOW, "  原因 = VPD 偏低");

    /* VPD 迟滞带：22C/68% → VPD≈0.845，落在 0.70~0.90 之间，
     * 正在转 → 保持；没在转 → 不启动。这就是"不抖"的关键。 */
    float v = care_vpd_kpa(22.0f, 68.0f);
    char buf[96];
    snprintf(buf, sizeof(buf), "VPD=%.3f 应落在 0.70~0.90", v);
    ok(v > 0.70f && v < 0.90f, "22C/68% 落在迟滞带内", buf);

    expect_fan(&cfg, true, 22.0f, 68.0f, true, "迟滞带内 正在转 → 保持");
    expect_reason(&cfg, true, 22.0f, 68.0f, ENV_REASON_VPD_HOLD, "  原因 = 降湿迟滞");
    expect_fan(&cfg, false, 22.0f, 68.0f, false, "迟滞带内 没在转 → 不启动");
}

static void test_vpd_branch(void)
{
    printf("[VPD 分支]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;

    /* 22C/72% → VPD≈0.739，高于 0.70（不在"太潮"区），且没到防霉 80% */
    float v = care_vpd_kpa(22.0f, 72.0f);
    char buf[96];
    snprintf(buf, sizeof(buf), "VPD=%.3f", v);
    ok(v > 0.70f, "22C/72% 的 VPD 仍在 0.70 以上", buf);
    expect_fan(&cfg, false, 22.0f, 72.0f, false, "22C/72% 没在转 → 不启动");

    /* 空气太干（31%）→ 绝不吹风，吹了更干 */
    expect_fan(&cfg, false, 22.9f, 31.0f, false, "22.9C/31%（VPD≈1.93 太干）→ 关");

    /* 极端：0C/95% → 防霉优先，开 */
    expect_fan(&cfg, false, 0.0f, 95.0f, true, "0C/95% → 开（防霉绝对优先）");
}

/* 顺序安全的断言：先跑喷淋决策，再比较，最后打印真实原因 */
static void expect_mist(const env_config_t *cfg, bool mist_now, bool fan_on,
                        float t, float rh, bool want, const char *name)
{
    env_reason_t r = ENV_REASON_NONE;
    bool got = care_env_decide_mist(cfg, mist_now, fan_on, t, rh, &r);
    char buf[160];
    snprintf(buf, sizeof(buf), "got %s（%s）", got ? "喷" : "不喷",
             care_env_reason_str(r));
    ok(got == want, name, buf);
}

static void expect_mist_reason(const env_config_t *cfg, bool mist_now, bool fan_on,
                               float t, float rh, env_reason_t want, const char *name)
{
    env_reason_t r = ENV_REASON_NONE;
    care_env_decide_mist(cfg, mist_now, fan_on, t, rh, &r);
    char buf[160];
    snprintf(buf, sizeof(buf), "got %s", care_env_reason_str(r));
    ok(r == want, name, buf);
}

static void test_mist(void)
{
    printf("[加湿：下界 58%% + 迟滞 10%%]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;

    expect_mist(&cfg, false, false, 22.0f, 50.0f, true,  "22C/50% 不在喷 → 开始加湿");
    expect_mist_reason(&cfg, false, false, 22.0f, 50.0f, ENV_REASON_MIST_DRY,
                       "  原因 = 空气偏干");

    /* 迟滞：喷着的时候不能一超过 58 就停，否则一喷一停地抖 */
    expect_mist(&cfg, false, false, 22.0f, 57.9f, true,  "57.9% 不在喷 → 喷");
    expect_mist(&cfg, true,  false, 22.0f, 65.0f, true,  "65% 正在喷 → 继续（迟滞）");
    expect_mist_reason(&cfg, true, false, 22.0f, 65.0f, ENV_REASON_MIST_HOLD,
                       "  原因 = 迟滞保持");
    expect_mist(&cfg, true,  false, 22.0f, 68.0f, false, "68% 到上界 → 停");
    expect_mist(&cfg, true,  false, 22.0f, 70.0f, false, "70% 正在喷 → 停");

    /* 边界：正好 58% 不启动（判据是 < rh_min） */
    expect_mist(&cfg, false, false, 22.0f, 58.0f, false, "58% 正好在下界 → 不启动");
    /* 没在喷的时候，60% 也不该启动（不在迟滞带内） */
    expect_mist(&cfg, false, false, 22.0f, 60.0f, false, "60% 没在喷 → 不启动");
}

static void test_mist_blocks(void)
{
    printf("[加湿的三道封锁]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;

    /* ① 通风中绝不喷——这是最重要的一条 */
    expect_mist(&cfg, false, true, 22.0f, 40.0f, false, "通风中 + 很干(40%) → 也不喷");
    expect_mist_reason(&cfg, false, true, 22.0f, 40.0f, ENV_REASON_MIST_BLOCKED_FAN,
                       "  原因 = 正在通风");
    /* 已经喷着、风扇突然开了 → 立刻停 */
    expect_mist(&cfg, true, true, 22.0f, 50.0f, false, "喷着时风扇启动 → 立刻停");

    /* ② 到防霉阈值（80%）就该风扇干活，不是继续加湿 */
    expect_mist(&cfg, false, false, 22.0f, 85.0f, false, "85% → 不喷（够湿）");
    expect_mist_reason(&cfg, false, false, 22.0f, 85.0f, ENV_REASON_MIST_BLOCKED_WET,
                       "  原因 = 已经够湿");

    /* ③ 温度低于 temp_min(18C)：越喷越冷 */
    expect_mist(&cfg, false, false, 10.0f, 40.0f, false, "10C/40% → 不喷（太冷）");
    expect_mist_reason(&cfg, false, false, 10.0f, 40.0f, ENV_REASON_MIST_BLOCKED_COLD,
                       "  原因 = 温度过低");
    expect_mist(&cfg, false, false, 18.0f, 40.0f, true,  "正好 18C → 允许喷（判据是 <）");
}

/* 全域扫描：不管温湿度怎么组合，风扇和喷淋都不能同时开 */
static void test_mist_invariant(void)
{
    printf("[不变量：风扇与喷淋永不同时开]\n");
    const env_config_t cfg = ENV_CONFIG_DEFAULT;
    int bad = 0, total = 0;

    for (float t = 0.0f; t <= 40.0f; t += 1.0f) {
        for (float rh = 10.0f; rh <= 100.0f; rh += 1.0f) {
            total++;
            bool fan  = care_env_decide_fan(&cfg, false, t, rh, NULL);
            bool mist = care_env_decide_mist(&cfg, false, fan, t, rh, NULL);
            if (fan && mist) bad++;
        }
    }

    char buf[96];
    snprintf(buf, sizeof(buf), "%d/%d 组冲突", bad, total);
    ok(bad == 0, "全域扫描无冲突", buf);

    /* 2×2 组合表里，fan=false 才有可能喷 */
    ok(!care_env_decide_mist(&cfg, true, true, 22.0f, 30.0f, NULL),
       "fan_on=1 时无论多干都不喷", NULL);
    ok(care_env_decide_mist(&cfg, true, false, 22.0f, 30.0f, NULL),
       "fan_on=0 且偏干 → 喷", NULL);
}

static void test_robust(void)
{
    printf("[健壮性]\n");
    env_reason_t r = ENV_REASON_NONE;
    ok(care_env_decide_fan(NULL, true, 25.0f, 50.0f, &r) == true,
       "cfg=NULL 且在转 → 保持现状", NULL);
    ok(care_env_decide_fan(NULL, false, 25.0f, 50.0f, NULL) == false,
       "reason=NULL 不崩", NULL);
    ok(care_env_decide_fan(NULL, false, 25.0f, 50.0f, NULL) == false,
       "cfg=NULL 且没转 → 保持关", NULL);

    ok(care_env_decide_mist(NULL, true, false, 25.0f, 30.0f, &r) == true,
       "喷淋 cfg=NULL 且在喷 → 保持现状", NULL);
    ok(care_env_decide_mist(NULL, false, false, 25.0f, 30.0f, NULL) == false,
       "喷淋 cfg=NULL 且没喷 → 保持关", NULL);
    ok(care_env_decide_mist(NULL, false, true, 25.0f, 30.0f, NULL) == false,
       "喷淋 cfg=NULL 但风扇在转 → 仍然不喷（不变量压过一切）", NULL);
}

int main(void)
{
    printf("=== care_env host test ===\n");
    test_vpd();
    test_priority();
    test_hysteresis();
    test_vpd_branch();
    test_mist();
    test_mist_blocks();
    test_mist_invariant();
    test_robust();

    printf("\n%d 项检查，%d 个失败\n", checks, fails);
    return fails == 0 ? 0 : 1;
}
