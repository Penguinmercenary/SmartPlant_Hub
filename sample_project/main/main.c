/*
 * 智能花盆 P0 —— 第 4 步：自动浇水闭环
 *
 * 功能：每 2 秒读一次温湿度(SHT30) + 土壤湿度(ADS1115)。
 *       土壤干了 → GPIO47 拉高开泵浇 5 秒 → 关泵 → 等 30 秒渗透 → 继续监测。
 *       全程 OLED 显示 + 串口打印。
 *
 * 引脚（GOOUUU ESP32-S3-CAM V1.5）：
 *   SDA = GPIO1, SCL = GPIO14
 *   泵  = GPIO47（MOS 模块高电平触发）
 *   OLED=0x3C, SHT30=0x44, ADS1115=0x48
 */

#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <stdlib.h>
#include <math.h>
#include <time.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_err.h"
#include "esp_check.h"
#include "esp_timer.h"
#include "driver/i2c_master.h"
#include "driver/gpio.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_wifi.h"
#include "esp_wifi_default.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "lwip/sockets.h"
#include "lwip/inet.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "mqtt_client.h"
#include "secrets.h"
#include "pca9685.h"
#include "bh1750.h"
#include "webserver.h"
#include "cam.h"
#include "care_env.h"
#include "express.h"

static const char *TAG = "plant";

/* 交互记录（定义在文件后面，这里先声明：土壤标定那边早就用到了） */
static void ai_log_add(const char *kind, const char *text);

/* ============ 引脚 & 地址 ============ */
/* ⚠️ I2C 端口分配（已按实际拉下来的 esp32-camera 2.1.9 核对）：
 * 它的 Kconfig 里
 *     choice SCCB_HARDWARE_I2C_PORT
 *         default SCCB_HARDWARE_I2C_PORT1        ← 2.1.9 默认就是 1 号口
 * 生成到 sdkconfig 是 CONFIG_SCCB_HARDWARE_I2C_PORT1=y，
 * 于是 SCCB_Init() 会在 **I2C port 1** 上 i2c_new_master_bus()（引脚 GPIO4/5）。
 * 所以主 I2C 必须待在 **I2C_NUM_0**，两边才不打架。
 *
 * 如果哪天有人把 SCCB 改成 PORT0（或换了个默认值不同的版本），
 * 报错会是 "failed to install SCCB I2C master bus on port N" —— 那时把这里换成另一个号即可。
 * 另外 camera_config_t.sccb_i2c_port 帮不上忙：驱动里是
 *     if (config->pin_sccb_sda != -1) SCCB_Init(pins);   // 我们走这条
 *     else                           SCCB_Use_Port(...);
 * 我们传了 pin_sccb_sda=4，所以那个字段根本不会读。 */
#define I2C_PORT     I2C_NUM_0
#define PIN_SDA      GPIO_NUM_1
#define PIN_SCL      GPIO_NUM_14
#define I2C_FREQ_HZ  100000

#define PIN_PUMP     GPIO_NUM_47   /* MOS 模块 IO 脚，高电平 = 开泵 */

#define ADDR_SHT30     0x44
#define ADDR_OLED      0x3C
#define ADDR_ADS1115   0x48

/* ============ 浇水参数 ============ */
/* 土壤湿度【高于】阈值(mV)就认为"干"，需要浇水。
 * 你的传感器是反的——越干电压越高、越湿越低。
 * 阈值不再写死：走下面的「土壤标定」，存 NVS，运行时可变（对应
 * ARCHITECTURE §5.1 的 care_plan.soil_dry_mv / soil_wet_mv 设计）。 */

#define WATER_DURATION_MS      5000    /* 每次浇水 5 秒 */
#define SOAK_TIME_MS           30000   /* 浇完等 30 秒，让水渗透再重新判断 */

/* 两次自动浇水的最小间隔。5 分钟太危险（1 小时能浇 12 次，泡烂根），
 * 真养花用 6 小时；调小这个值只适合台面测试，而且请配合手动浇水。 */
#define MIN_WATER_INTERVAL_MS  (6 * 3600 * 1000)

/* 防抖：连续 N 次采样（每 2 秒一次）都判"干"才动手，滤掉单次噪声。 */
#define DRY_CONFIRM_SAMPLES    3

/* 开机后多久才允许自动浇水。避免每次重启/OTA 都浇一次水（泵空转）。 */
#define AUTO_WATER_ARM_MS      60000

/* ============ 土壤标定（NVS 持久化） ============ */
/* 用法：页面点「记下干值」（传感器悬空/干土里）→ 点「记下湿值」（泡在水里）
 *       → 自动算阈值 = wet + (dry - wet) * 65%，存 NVS，立即生效。
 * 没标定过（阈值=0）时自动浇水全程禁用，只能手动浇。
 * NVS namespace "care"：dry_mv / wet_mv / thr_mv。 */
#define SOIL_CAL_NS        "care"
#define SOIL_CAL_DRY_RATIO 65        /* 阈值取"靠干的一端"的百分比 */

static int32_t g_soil_dry_mv = 0;    /* 空气/干土读数 */
static int32_t g_soil_wet_mv = 0;    /* 泡水读数 */
static int32_t g_soil_thr_mv = 0;    /* 0 = 未标定 → 自动浇水禁用 */

/* ===== 空盆状态 =====
 * 盆里没植物时，土壤读数是"空气/干土"，自动浇水会白浇、AI 决策毫无意义
 * （它在照顾一个不存在的东西）。所以这个状态必须是一等公民。
 * 默认 EMPTY：第一次上电不会乱浇水，用户放上植物后网页点一下开关。 */
static bool g_pot_empty = true;

#define POT_NS "pot"

static void pot_state_load(void)
{
    nvs_handle_t h;
    if (nvs_open(POT_NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGW(TAG, "没有保存过盆状态 → 按空盆处理（自动浇水/AI 已暂停）");
        return;
    }
    uint8_t v = 1;
    if (nvs_get_u8(h, "empty", &v) == ESP_OK) g_pot_empty = (v != 0);
    nvs_close(h);
    ESP_LOGI(TAG, "读回盆状态：%s", g_pot_empty ? "空盆" : "有植物");
}

static esp_err_t pot_state_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(POT_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_u8(h, "empty", g_pot_empty ? 1 : 0);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void soil_cal_load(void)
{
    nvs_handle_t h;
    if (nvs_open(SOIL_CAL_NS, NVS_READONLY, &h) != ESP_OK) {
        ESP_LOGW(TAG, "没有保存过土壤标定 → 自动浇水禁用（页面可标定）");
        return;
    }
    nvs_get_i32(h, "dry_mv", &g_soil_dry_mv);
    nvs_get_i32(h, "wet_mv", &g_soil_wet_mv);
    nvs_get_i32(h, "thr_mv", &g_soil_thr_mv);
    nvs_close(h);
    ESP_LOGI(TAG, "读回标定：干 %ld mV / 湿 %ld mV → 阈值 %ld mV",
             (long)g_soil_dry_mv, (long)g_soil_wet_mv, (long)g_soil_thr_mv);
}

static esp_err_t soil_cal_save(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(SOIL_CAL_NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;
    nvs_set_i32(h, "dry_mv", g_soil_dry_mv);
    nvs_set_i32(h, "wet_mv", g_soil_wet_mv);
    nvs_set_i32(h, "thr_mv", g_soil_thr_mv);
    err = nvs_commit(h);
    nvs_close(h);
    return err;
}

/* 记一次标定采样：is_dry=true 记"干"，false 记"湿"。两个都记了才算阈值。 */
static esp_err_t soil_cal_capture(bool is_dry, int mv)
{
    if (is_dry) g_soil_dry_mv = mv; else g_soil_wet_mv = mv;

    if (g_soil_dry_mv > 0 && g_soil_wet_mv > 0) {
        if (g_soil_dry_mv <= g_soil_wet_mv) {
            ESP_LOGE(TAG, "标定无效：干值(%ld) 必须 > 湿值(%ld)，两次点反了？",
                     (long)g_soil_dry_mv, (long)g_soil_wet_mv);
            g_soil_thr_mv = 0;
        } else {
            g_soil_thr_mv = g_soil_wet_mv +
                (g_soil_dry_mv - g_soil_wet_mv) * SOIL_CAL_DRY_RATIO / 100;
            ESP_LOGI(TAG, "标定完成：干 %ld / 湿 %ld → 浇水阈值 %ld mV",
                     (long)g_soil_dry_mv, (long)g_soil_wet_mv, (long)g_soil_thr_mv);
            char m[64];
            snprintf(m, sizeof(m), "阈值 %ld mV（干 %ld / 湿 %ld）",
                     (long)g_soil_thr_mv, (long)g_soil_dry_mv, (long)g_soil_wet_mv);
            ai_log_add("标定", m);
        }
    }
    return soil_cal_save();
}

/* ============ 环境控制器配置 ============ */
/* 决策逻辑本身在 components/care_env（纯逻辑，PC 上跑 host test：
 *   gcc ... components/care_env/test/host/test_care_env.c -lm
 * 这里只放"策略参数"和"是否真的执行"的开关。
 *
 * 优先级（ARCHITECTURE §4）：防霉通风 > 温度 > VPD。
 * 现在处于 **干跑（dry-run）**：只算决策并打日志，不真的开关风扇。
 * 观察几天确认决策合理后，把 ENV_DRY_RUN 改成 0（执行仍只经 set_fan()）。 */
static const env_config_t s_env_cfg = ENV_CONFIG_DEFAULT;
#define ENV_DRY_RUN         1      /* 1 = 只打日志，不实际开关风扇 */

/* ============ 巴法云 MQTT（双向控制） ============ */
/* 订阅主题收命令（小程序里发到这个主题）；上报数据发 主题/up（只更新云端，不回声） */
#define BEMFA_TOPIC_SUB   "esp32smartplant"
#define BEMFA_TOPIC_UP    "esp32smartplant/up"

/* WiFi/微信/API key 的敏感配置在 secrets.h 里（已 gitignore，勿提交） */

/* ============ I2C 句柄 ============ */
static i2c_master_bus_handle_t bus_handle = NULL;
static i2c_master_dev_handle_t sht30_dev   = NULL;
static i2c_master_dev_handle_t oled_dev    = NULL;
static i2c_master_dev_handle_t ads_dev     = NULL;
static pca9685_handle_t pwm                = NULL;
static bh1750_handle_t bh1750              = NULL;

/* 最新传感器读数（主循环更新，AI 任务读取，避免并发读 I2C） */
static float g_temp = 0.0f, g_hum = 0.0f, g_lux = 0.0f;
static int g_soil_mv = 0;
static int g_light_pct = 0;

/* ============ OLED（SSD1306/SSD1315）============ */
#define OLED_W         128
#define OLED_H         64
#define OLED_BUF_SIZE  (OLED_W * OLED_H / 8)

static uint8_t fb[OLED_BUF_SIZE];

static void oled_clear(void) { memset(fb, 0, sizeof(fb)); }

static void oled_flush(void)
{
    uint8_t setup[] = {0x00, 0x21, 0x00, 0x7F, 0x22, 0x00, 0x07};
    i2c_master_transmit(oled_dev, setup, sizeof(setup), 100);
    for (int i = 0; i < OLED_BUF_SIZE; i += 128) {
        uint8_t buf[129];
        buf[0] = 0x40;
        memcpy(buf + 1, fb + i, 128);
        i2c_master_transmit(oled_dev, buf, sizeof(buf), 100);
    }
}

static void oled_init(void)
{
    const uint8_t init[] = {
        0xAE, 0xD5, 0x80, 0xA8, 0x3F, 0xD3, 0x00, 0x40, 0x8D, 0x14,
        0x20, 0x00, 0xA1, 0xC8, 0xDA, 0x12, 0x81, 0xCF, 0xD9, 0xF1,
        0xDB, 0x40, 0xA4, 0xA6, 0xAF,
    };
    uint8_t buf[1 + sizeof(init)];
    buf[0] = 0x00;
    memcpy(buf + 1, init, sizeof(init));
    i2c_master_transmit(oled_dev, buf, sizeof(buf), 100);
    oled_clear();
    oled_flush();
}

static void oled_set_pixel(int x, int y, bool on)
{
    if (x < 0 || x >= OLED_W || y < 0 || y >= OLED_H) return;
    if (on) fb[x + (y / 8) * OLED_W] |=  (1 << (y & 7));
    else    fb[x + (y / 8) * OLED_W] &= ~(1 << (y & 7));
}

/* ============ 5x7 字体（列优先，低位在上） ============ */
static const uint8_t *glyph(char c)
{
    static const uint8_t g0[5]  = {0x3E,0x51,0x49,0x45,0x3E}; /* 0 */
    static const uint8_t g1[5]  = {0x00,0x42,0x7F,0x40,0x00}; /* 1 */
    static const uint8_t g2[5]  = {0x42,0x61,0x51,0x49,0x46}; /* 2 */
    static const uint8_t g3[5]  = {0x21,0x41,0x45,0x4B,0x31}; /* 3 */
    static const uint8_t g4[5]  = {0x18,0x14,0x12,0x7F,0x10}; /* 4 */
    static const uint8_t g5[5]  = {0x27,0x45,0x45,0x45,0x39}; /* 5 */
    static const uint8_t g6[5]  = {0x3C,0x4A,0x49,0x49,0x30}; /* 6 */
    static const uint8_t g7[5]  = {0x01,0x71,0x09,0x05,0x03}; /* 7 */
    static const uint8_t g8[5]  = {0x36,0x49,0x49,0x49,0x36}; /* 8 */
    static const uint8_t g9[5]  = {0x06,0x49,0x49,0x29,0x1E}; /* 9 */
    static const uint8_t gA[5]  = {0x7E,0x11,0x11,0x11,0x7E}; /* A */
    static const uint8_t gC[5]  = {0x3E,0x41,0x41,0x41,0x22}; /* C */
    static const uint8_t gD[5]  = {0x7F,0x41,0x41,0x22,0x1C}; /* D */
    static const uint8_t gE[5]  = {0x7F,0x49,0x49,0x49,0x41}; /* E */
    static const uint8_t gG[5]  = {0x3E,0x41,0x41,0x51,0x73}; /* G */
    static const uint8_t gH[5]  = {0x7F,0x08,0x08,0x08,0x7F}; /* H */
    static const uint8_t gI[5]  = {0x00,0x41,0x7F,0x41,0x00}; /* I */
    static const uint8_t gK[5]  = {0x7F,0x08,0x14,0x22,0x41}; /* K */
    static const uint8_t gL[5]  = {0x7F,0x40,0x40,0x40,0x40}; /* L */
    static const uint8_t gM[5]  = {0x7F,0x02,0x0C,0x02,0x7F}; /* M */
    static const uint8_t gN[5]  = {0x7F,0x04,0x08,0x10,0x7F}; /* N */
    static const uint8_t gO[5]  = {0x3E,0x41,0x41,0x41,0x3E}; /* O */
    static const uint8_t gP[5]  = {0x7F,0x09,0x09,0x09,0x06}; /* P */
    static const uint8_t gR[5]  = {0x7F,0x09,0x19,0x29,0x46}; /* R */
    static const uint8_t gS[5]  = {0x26,0x49,0x49,0x49,0x36}; /* S */
    static const uint8_t gT[5]  = {0x01,0x01,0x7F,0x01,0x01}; /* T */
    static const uint8_t gU[5]  = {0x3F,0x40,0x40,0x40,0x3F}; /* U */
    static const uint8_t gW[5]  = {0x3F,0x40,0x38,0x40,0x3F}; /* W */
    static const uint8_t gY[5]  = {0x07,0x08,0x70,0x08,0x07}; /* Y */
    static const uint8_t gm[5]  = {0x7C,0x04,0x78,0x04,0x78}; /* m */
    static const uint8_t gV[5]  = {0x07,0x18,0x60,0x18,0x07}; /* V */
    static const uint8_t gsp[5] = {0x00,0x00,0x00,0x00,0x00}; /* 空格 */
    static const uint8_t gdot[5]= {0x00,0x60,0x60,0x00,0x00}; /* . */
    static const uint8_t gpct[5]= {0x63,0x13,0x08,0x64,0x63}; /* % */

    switch (c) {
        case '0': return g0;  case '1': return g1;  case '2': return g2;
        case '3': return g3;  case '4': return g4;  case '5': return g5;
        case '6': return g6;  case '7': return g7;  case '8': return g8;
        case '9': return g9;  case 'A': return gA;  case 'C': return gC;
        case 'D': return gD;  case 'E': return gE;  case 'G': return gG;
        case 'H': return gH;  case 'I': return gI;  case 'K': return gK;
        case 'L': return gL;  case 'M': return gM;  case 'N': return gN;
        case 'O': return gO;  case 'P': return gP;  case 'R': return gR;
        case 'S': return gS;  case 'T': return gT;  case 'U': return gU;
        case 'W': return gW;  case 'Y': return gY;  case 'm': return gm;
        case 'V': return gV;  case '.': return gdot; case '%': return gpct;
        default:  return gsp;
    }
}

static void oled_char(int col, int row, char c)
{
    const uint8_t *g = glyph(c);
    int x0 = col * 6, y0 = row * 8;
    for (int cx = 0; cx < 5; cx++)
        for (int ry = 0; ry < 7; ry++)
            if (g[cx] & (1 << ry))
                oled_set_pixel(x0 + cx, y0 + ry, true);
}

static void oled_string(int col, int row, const char *s)
{
    while (*s) oled_char(col++, row, *s++);
}

/* ============ SHT30 ============ */
static esp_err_t sht30_read(float *temp, float *hum)
{
    uint8_t cmd[2] = {0x2C, 0x06};
    esp_err_t err = i2c_master_transmit(sht30_dev, cmd, 2, 100);
    if (err != ESP_OK) return err;
    uint8_t data[6] = {0};
    err = i2c_master_receive(sht30_dev, data, 6, 100);
    if (err != ESP_OK) return err;
    uint16_t t_raw = (data[0] << 8) | data[1];
    uint16_t h_raw = (data[3] << 8) | data[4];
    *temp = -45.0f + 175.0f * (float)t_raw / 65535.0f;
    *hum  = 100.0f * (float)h_raw / 65535.0f;
    return ESP_OK;
}

/* ============ ADS1115 ============ */
static esp_err_t ads1115_read_raw(int16_t *out)
{
    uint8_t config[3] = {0x01, 0x83, 0x80};   /* 单次，AIN0-GND，±4.096V，128SPS */
    esp_err_t err = i2c_master_transmit(ads_dev, config, 3, 100);
    if (err != ESP_OK) return err;
    vTaskDelay(pdMS_TO_TICKS(15));
    uint8_t reg = 0x00;
    err = i2c_master_transmit(ads_dev, &reg, 1, 100);
    if (err != ESP_OK) return err;
    uint8_t data[2] = {0};
    err = i2c_master_receive(ads_dev, data, 2, 100);
    if (err != ESP_OK) return err;
    *out = (int16_t)((data[0] << 8) | data[1]);
    return ESP_OK;
}

/* ============ 补光灯 / 风扇：PCA9685 组件（components/pca9685）============ */
/* CH0 → 四路MOS 第1路 → 灯带；CH1 → 四路MOS 第2路 → 风扇。
 * 这两个通道只有本文件能动（执行器单一 owner），Web/MQTT/AI 都只能调下面的
 * set_light_pct() / set_fan()，不许自己碰 pca9685_*。
 *
 * ⚠️ PCA 的通道号 ≠ MOS 的 OUT 编号，两者由接线决定（PCA CHn 黄针 → PWMx → OUTx）。
 * 实际接线（2026-11）：
 *   灯带：PCA CH4 → PWM4 → OUT4   ← CH 号和 OUT 号对齐，不会记混
 *   风扇：PCA CH1 → PWM2 → OUT2
 *   泵  ：GPIO47  → PWM3 → OUT3（不走 PCA）
 * 想改通道只改下面两个宏 + 挪那根黄针，其他代码不动。 */
#define PCA_CH_LIGHT    4
#define PCA_CH_FAN      1

/* 灯带 2m = 2.4A@5V 满亮。5V_X 只有一个 5V/3A 充电头，
 * 灯带 + 风扇 + 泵 会顶到 3A 上限 → 补光灯封顶 80%（约 1.9A）留余量。
 * 换成 5V/5A 适配器后再把这个值调大（只改这一处）。 */
#define LIGHT_MAX_PCT   80

static bool g_fan_on = false;

/* 浇水进度（给网页画进度条 / 倒计时）；0 表示没在浇 */
static int64_t g_pump_until_ms = 0;
static int     g_pump_total_s  = 0;

/* 唯一的补光灯入口：限幅 + 记录实际值。返回实际生效的百分比。 */
static int set_light_pct(int pct)
{
    if (pct < 0) pct = 0;
    if (pct > LIGHT_MAX_PCT) {
        ESP_LOGW(TAG, "补光灯请求 %d%% 超上限，限到 %d%%（电源预算）", pct, LIGHT_MAX_PCT);
        pct = LIGHT_MAX_PCT;
    }
    if (!pwm) {                       /* PCA9685 没接好：记下意图但不动硬件 */
        g_light_pct = 0;
        return 0;
    }
    if (pca9685_set_duty_percent(pwm, PCA_CH_LIGHT, (float)pct) == ESP_OK) {
        g_light_pct = pct;
        /* 呼吸灯每 2 秒都在微调，不能每次都打日志（会刷屏）。
         * 只在变化 ≥5% 时记一条，排查够用。 */
        static int last_logged = -100;
        if (last_logged < 0 || abs(pct - last_logged) >= 5) {
            ESP_LOGI(TAG, "补光灯 CH%d = %d%%", PCA_CH_LIGHT, pct);
            last_logged = pct;
        }
    } else {
        ESP_LOGW(TAG, "补光灯 CH%d 写入失败（I2C 0x40？）", PCA_CH_LIGHT);
    }
    return g_light_pct;
}

/* 唯一的电风扇入口。on=true 全速，on=false 关。 */
static esp_err_t set_fan(bool on)
{
    if (!pwm) return ESP_ERR_INVALID_STATE;
    esp_err_t err = pca9685_set_duty_percent(pwm, PCA_CH_FAN, on ? 100.0f : 0.0f);
    if (err == ESP_OK) g_fan_on = on;
    return err;
}

/* ============ 浇水状态机 ============ */
typedef enum { WS_IDLE, WS_WATERING, WS_SOAKING } water_state_t;
static water_state_t ws = WS_IDLE;
static int64_t ws_time = 0;          /* 当前状态起始时间(ms) */
static int64_t last_water_ms = -MIN_WATER_INTERVAL_MS;  /* 负数=还没浇过水 */
static bool pump_on = false;
static int dry_cnt = 0;              /* 连续判"干"的采样次数（防抖） */

/* ============ 微信推送（企业微信群机器人） ============ */
static void wecom_send(const char *content)
{
    char post_data[512];
    snprintf(post_data, sizeof(post_data),
             "{\"msgtype\":\"text\",\"text\":{\"content\":\"%s\"}}", content);

    esp_http_client_config_t cfg = {
        .url = WECOM_WEBHOOK,
        .method = HTTP_METHOD_POST,
        .timeout_ms = 10000,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    esp_http_client_set_header(client, "Content-Type", "application/json; charset=utf-8");
    esp_http_client_set_post_field(client, post_data, strlen(post_data));
    esp_err_t err = esp_http_client_perform(client);
    if (err == ESP_OK) {
        ESP_LOGI(TAG, "微信推送成功 HTTP %d", esp_http_client_get_status_code(client));
    } else {
        ESP_LOGE(TAG, "微信推送失败: %s", esp_err_to_name(err));
    }
    esp_http_client_cleanup(client);
}

/* TLS 握手很吃栈，主任务栈不够，用一个大栈的独立任务来发 */
static void wecom_send_task(void *arg)
{
    wecom_send((const char *)arg);
    vTaskDelete(NULL);
}

static void wecom_send_async(const char *content)
{
    xTaskCreate(wecom_send_task, "wecom", 12288, (void *)content, 5, NULL);
}

/* ============ DeepSeek AI 决策 ============ */
/* HTTP 响应缓冲：每个调用用独立局部实例（经 user_data 传入），
 * 这样 ai_agent_task 和 mqtt_cmd_task 同时调 DeepSeek 也不会互相踩内存 */
typedef struct {
    char buf[2048];
    int  len;
} http_resp_t;

/* 收集 HTTP 响应体 */
static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
    http_resp_t *r = (http_resp_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA) {
        if (r->len + evt->data_len < (int)sizeof(r->buf)) {
            memcpy(r->buf + r->len, evt->data, evt->data_len);
            r->len += evt->data_len;
        }
    }
    return ESP_OK;
}

/* 通用：把 system + user 发给 DeepSeek，提取 content 字段写到 out */
static int deepseek_chat(const char *system_prompt, const char *user_msg, char *out, size_t maxlen)
{
    char req[1024];
    snprintf(req, sizeof(req),
        "{\"model\":\"deepseek-chat\",\"messages\":["
        "{\"role\":\"system\",\"content\":\"%s\"},"
        "{\"role\":\"user\",\"content\":\"%s\"}],"
        "\"stream\":false}",
        system_prompt, user_msg);

    http_resp_t resp = {0};
    esp_http_client_config_t cfg = {
        .url = "https://api.deepseek.com/chat/completions",
        .method = HTTP_METHOD_POST,
        .timeout_ms = 30000,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .event_handler = http_event_handler,
        .user_data = &resp,
    };
    esp_http_client_handle_t client = esp_http_client_init(&cfg);
    esp_http_client_set_header(client, "Content-Type", "application/json");
    char auth[128];
    snprintf(auth, sizeof(auth), "Bearer %s", DEEPSEEK_API_KEY);
    esp_http_client_set_header(client, "Authorization", auth);
    esp_http_client_set_post_field(client, req, strlen(req));
    esp_err_t err = esp_http_client_perform(client);
    int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || status != 200) {
        ESP_LOGE(TAG, "DeepSeek 调用失败 err=%s status=%d", esp_err_to_name(err), status);
        return -1;
    }
    resp.buf[resp.len] = '\0';
    ESP_LOGI(TAG, "DeepSeek 原始回复: %s", resp.buf);

    /* 提取 content 字段 */
    const char *key = "\"content\":\"";
    const char *p = strstr(resp.buf, key);
    if (!p) return -1;
    p += strlen(key);
    const char *end = strchr(p, '"');
    if (!end) return -1;
    size_t len = end - p;
    if (len >= maxlen) len = maxlen - 1;
    memcpy(out, p, len);
    out[len] = '\0';
    return 0;
}

/* 定时自动决策：根据传感器数据问 DeepSeek 要不要浇水 */
static int deepseek_decision(char *decision, size_t maxlen)
{
    int t_deg = (int)(g_temp + 0.5f);   /* 温度取整，避免浮点格式化问题 */
    int h_pct = (int)(g_hum + 0.5f);
    char user_msg[256];
    snprintf(user_msg, sizeof(user_msg),
        "土壤湿度 %d mV。注意这个传感器读数越高越干、越低越湿，高于 150 mV 才算干、需要浇水。当前空气温度 %d 度，空气湿度 %d%%，光照 %.0f lx。需要浇水吗？",
        g_soil_mv, t_deg, h_pct, g_lux);
    const char *sys = "你是智能花盆管家。根据传感器数据判断是否浇水，只回复两种格式之一：需要浇水回复 WATER <秒数>，例如 WATER 5；不需要回复 NONE。不要回复其他内容。";
    return deepseek_chat(sys, user_msg, decision, maxlen);
}

/* 双向控制：处理用户消息。既支持执行动作(WATER/LIGHT)，也支持回答问题 */
static int deepseek_handle_message(const char *user_cmd, char *out, size_t maxlen)
{
    int t_deg = (int)(g_temp + 0.5f);
    int h_pct = (int)(g_hum + 0.5f);
    char user_msg[512];
    snprintf(user_msg, sizeof(user_msg),
        "当前传感器：空气温度 %d 度，空气湿度 %d%%，土壤湿度 %d mV（阈值 150，越高越干），光照 %.0f lx。用户说：%s",
        t_deg, h_pct, g_soil_mv, g_lux, user_cmd);

    const char *sys = "你是智能花盆管家，有实时传感器数据。根据用户的话回复：1.用户让你执行动作，浇水回复 WATER <秒数>（1到30秒），补光灯回复 LIGHT <0到100>（0是关，100是最亮）。2.用户问问题比如温湿度、土壤、状态，直接用一句人话回答。3.既不是动作也不是问题，回复 NONE。只回复一种格式，不要解释，不要多余内容。";

    return deepseek_chat(sys, user_msg, out, maxlen);
}

/* AI 管家任务：定期问 DeepSeek 要不要浇水 */
static void ai_agent_task(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(10000));   /* 启动后 10 秒做第一次决策 */

    while (1) {
        char decision[64];
        /* 空盆：没有植物可照顾，问 AI 纯属浪费流量，还会让它对空气做判断 */
        if (g_pot_empty) {
            vTaskDelay(pdMS_TO_TICKS(30000));
            continue;
        }
        if (deepseek_decision(decision, sizeof(decision)) != 0) {
            ESP_LOGW(TAG, "AI 决策失败，跳过本轮");
            ai_log_add("离线", "AI 决策失败（外网不通或 DeepSeek 无响应）");
        } else {
            ESP_LOGI(TAG, "AI 决策: %s", decision);
            ai_log_add("AI", decision);
            if (strstr(decision, "WATER") != NULL) {
                int seconds = 5;
                sscanf(decision, "WATER %d", &seconds);
                if (seconds <= 0 || seconds > 30) seconds = 5;

                int64_t now_ms = esp_timer_get_time() / 1000;
                /* 兜底：AI 可能误判，本地规则把关——土壤确实干 + 距上次浇水够久才执行 */
                if (g_soil_thr_mv > 0 && g_soil_mv > g_soil_thr_mv &&
                    (now_ms - last_water_ms) >= MIN_WATER_INTERVAL_MS) {
                    gpio_set_level(PIN_PUMP, 1);
                    vTaskDelay(pdMS_TO_TICKS(seconds * 1000));
                    gpio_set_level(PIN_PUMP, 0);
                    last_water_ms = esp_timer_get_time() / 1000;

                    char msg[128];
                    snprintf(msg, sizeof(msg), "主人，多肉渴了，我浇了 %d 秒水", seconds);
                    wecom_send(msg);
                    ESP_LOGI(TAG, "AI 浇水 %d 秒完成", seconds);
                } else {
                    ESP_LOGW(TAG, "AI 想浇水但被本地规则拦下（土壤 %d mV 不够干或距上次太近）", g_soil_mv);
                }
            }
        }
        vTaskDelay(pdMS_TO_TICKS(60000));   /* 每 60 秒决策一次 */
    }
}

/* ============ 巴法云 MQTT（双向控制） ============ */
static esp_mqtt_client_handle_t mqtt_client = NULL;
static QueueHandle_t cmd_queue = NULL;
static volatile bool mqtt_connected = false;

/* 执行一条动作指令：WATER <秒> / LIGHT <0-100> / FAN <0|1> / NONE */
static void execute_action(const char *action)
{
    if (strstr(action, "WATER") != NULL) {
        int seconds = 5;
        sscanf(action, "WATER %d", &seconds);
        if (seconds <= 0 || seconds > 30) seconds = 5;

        /* 手动浇水也要记账：之前这里只拨 GPIO，没更新 last_water_ms / pump_on，
         * 结果网页永远显示"本次开机后还没浇过水"，6 小时间隔护栏也不知道浇过了。 */
        int64_t t0 = esp_timer_get_time() / 1000;
        gpio_set_level(PIN_PUMP, 1);
        pump_on = true;
        g_pump_total_s = seconds;
        g_pump_until_ms = t0 + (int64_t)seconds * 1000;

        vTaskDelay(pdMS_TO_TICKS(seconds * 1000));

        gpio_set_level(PIN_PUMP, 0);
        pump_on = false;
        g_pump_until_ms = 0;
        last_water_ms = esp_timer_get_time() / 1000;

        char msg[128];
        snprintf(msg, sizeof(msg), "收到指令，浇了 %d 秒水", seconds);
        ai_log_add("浇水", msg);
        ESP_LOGI(TAG, "%s", msg);
        wecom_send_async(msg);
        if (mqtt_client) esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, msg, 0, 0, 0);
    } else if (strstr(action, "LIGHT") != NULL) {
        int pct = 50;
        sscanf(action, "LIGHT %d", &pct);
        int actual = set_light_pct(pct);          /* 限幅在 set_light_pct 里统一做 */
        char msg[128];
        snprintf(msg, sizeof(msg), "补光灯调到 %d%%", actual);
        ESP_LOGI(TAG, "%s", msg);
        wecom_send_async(msg);
        if (mqtt_client) esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, msg, 0, 0, 0);
    } else if (strstr(action, "FAN") != NULL) {
        int on = 1;
        sscanf(action, "FAN %d", &on);
        if (set_fan(on != 0) != ESP_OK) {
            ESP_LOGW(TAG, "风扇控制失败（PCA9685 未就绪）");
            return;
        }
        char msg[128];
        snprintf(msg, sizeof(msg), "风扇已%s", on ? "打开" : "关闭");
        ESP_LOGI(TAG, "%s", msg);
        wecom_send_async(msg);
        if (mqtt_client) esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, msg, 0, 0, 0);
    } else if (strstr(action, "POT") != NULL) {
        /* POT 0 = 盆里有植物；POT 1 = 空盆。存 NVS，掉电不丢。 */
        int empty = 1;
        sscanf(action, "POT %d", &empty);
        g_pot_empty = (empty != 0);
        if (pot_state_save() != ESP_OK) ESP_LOGW(TAG, "盆状态保存失败");
        if (g_pot_empty) {
            /* 切到空盆时顺手把泵关掉，别让它继续浇 */
            gpio_set_level(PIN_PUMP, 0);
            pump_on = false;
            ws = WS_IDLE;
        }
        char msg[128];
        snprintf(msg, sizeof(msg), g_pot_empty
                 ? "已切到空盆：自动浇水与 AI 决策暂停"
                 : "已放入植物：开始照顾");
        ESP_LOGI(TAG, "%s", msg);
        ai_log_add("设置", msg);
        wecom_send_async(msg);
        if (mqtt_client) esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, msg, 0, 0, 0);
    } else {
        ESP_LOGI(TAG, "指令无动作(NONE)");
    }
}

/* MQTT 事件回调 */
static void mqtt_event_handler(void *arg, esp_event_base_t base, int32_t event_id, void *event_data)
{
    esp_mqtt_event_t *evt = (esp_mqtt_event_t *)event_data;
    if (event_id == MQTT_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "巴法云 MQTT 已连接");
        mqtt_connected = true;
        esp_mqtt_client_subscribe(mqtt_client, BEMFA_TOPIC_SUB, 0);
        esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, "花盆上线啦", 0, 0, 0);
    } else if (event_id == MQTT_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "巴法云 MQTT 断开");
        mqtt_connected = false;
    } else if (event_id == MQTT_EVENT_DATA) {
        char msg[256];
        int len = evt->data_len < (int)sizeof(msg) - 1 ? evt->data_len : (int)sizeof(msg) - 1;
        memcpy(msg, evt->data, len);
        msg[len] = '\0';
        ESP_LOGI(TAG, "收到命令 topic=%.*s 内容=%s", evt->topic_len, evt->topic, msg);
        xQueueSend(cmd_queue, msg, 0);
    }
}

static void mqtt_app_start(void)
{
    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = BEMFA_MQTT_URI,
        .credentials.client_id = BEMFA_KEY,
        .credentials.username = BEMFA_KEY,
    };
    mqtt_client = esp_mqtt_client_init(&cfg);
    esp_mqtt_client_register_event(mqtt_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(mqtt_client);
}

/* 收到命令后：固定指令直接执行，自然语言丢给 DeepSeek（动作执行 / 问题回答） */
static void mqtt_cmd_task(void *arg)
{
    while (1) {
        char msg[256];
        if (xQueueReceive(cmd_queue, msg, portMAX_DELAY) != pdTRUE) continue;

        char out[256];
        /* 已经是固定指令就直接执行，省一次 API 调用 */
        if (strstr(msg, "WATER") || strstr(msg, "LIGHT")) {
            strncpy(out, msg, sizeof(out) - 1);
            out[sizeof(out) - 1] = '\0';
            ESP_LOGI(TAG, "动作: %s", out);
            execute_action(out);
            continue;
        }

        if (deepseek_handle_message(msg, out, sizeof(out)) != 0) {
            ESP_LOGW(TAG, "DeepSeek 解析失败，忽略这条消息");
            continue;
        }
        ESP_LOGI(TAG, "AI 回复: %s", out);
        ai_log_add("AI", out);

        if (strstr(out, "WATER") || strstr(out, "LIGHT")) {
            execute_action(out);
        } else if (strstr(out, "NONE") == NULL) {
            /* 是回答（不是动作、不是 NONE）→ 推企业微信 + 回推小程序 */
            wecom_send_async(out);
            if (mqtt_client) esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, out, 0, 0, 0);
            ESP_LOGI(TAG, "已回答并推送");
        }
    }
}

/* ============ WiFi：AP + STA 双模 ============ */
/* 为什么必须开 AP（这是踩过的坑）：
 * 之前是 STA-only，寄生在手机热点上。问题有两个：
 *   1. 每次用都得手动开热点；
 *   2. **手机自己访问不到热点里的设备**（安卓/鸿蒙的客户端隔离），所以手机上打不开页面。
 * 现在 ESP32 自己开一个热点 SmartPlant，地址**固定 192.168.4.1**，
 * 手机连上就能开；同时 STA 照旧去连外部 WiFi，MQTT / DeepSeek / 微信 不受影响。
 * 另外起了 mDNS，所以 http://smartplant.local 也能进（部分手机支持）。
 */
#define AP_SSID      "SmartPlant"
#define AP_PASS      "smartplant"     /* WPA2 要求至少 8 位 */
#define AP_CHANNEL   6
#define AP_MAX_CONN  4
#define PANEL_URL    "http://192.168.4.1/"

/* 强制门户（captive portal）开关：
 *   1 = 劫持 DNS，手机连上热点会自动弹出面板（方便）
 *   0 = 不劫持，系统不会弹「登录 SmartPlant」那种误导性提示，但要自己开浏览器输 IP
 * 那句「登录 XX」是安卓的措辞（它探测到门户就这么写），我们改不了；
 * 觉得它烦就把这里设成 0。 */
#define AP_CAPTIVE_PORTAL 1

static volatile bool wifi_connected = false;
static bool wecom_boot_sent = false;

/* STA（外网）重连退避。
 * 为什么必须退避：STA 连不上时如果无脑 esp_wifi_connect()，它会不停扫描/握手，
 * 每次都要抢走射频时间 —— 而 AP 和 STA 共用同一个天线，结果就是
 * **手机/电脑访问面板明显变慢**，日志也会被"断开重连"刷屏。
 * 策略：前 3 次立刻重试；4~8 次每 5 秒；之后 30 秒一次。 */
static esp_timer_handle_t s_sta_retry_timer = NULL;
static int s_sta_fail = 0;

static void sta_retry_cb(void *arg)
{
    (void)arg;
    esp_wifi_connect();
}

static void sta_retry_schedule(void)
{
    s_sta_fail++;
    uint32_t delay_ms = (s_sta_fail <= 3) ? 0 : (s_sta_fail <= 8 ? 5000 : 30000);

    if (delay_ms == 0) {
        esp_wifi_connect();
        return;
    }
    if (!s_sta_retry_timer) {
        const esp_timer_create_args_t args = {
            .callback = sta_retry_cb,
            .name = "sta_retry",
        };
        if (esp_timer_create(&args, &s_sta_retry_timer) != ESP_OK) {
            s_sta_retry_timer = NULL;
            esp_wifi_connect();     /* 建不出定时器就退回老办法 */
            return;
        }
    }
    esp_timer_stop(s_sta_retry_timer);      /* 没启动时会返回错误，忽略即可 */
    esp_timer_start_once(s_sta_retry_timer, (uint64_t)delay_ms * 1000);
    ESP_LOGW(TAG, "外部 WiFi 第 %d 次失败，%lu 秒后再试", s_sta_fail,
             (unsigned long)(delay_ms / 1000));
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_connected = false;
        sta_retry_schedule();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "有设备连上 SmartPlant 热点 → " PANEL_URL);
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *event = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "外部 WiFi 已连上 (外网地址 " IPSTR ")，云端功能可用", IP2STR(&event->ip_info.ip));
        wifi_connected = true;
        s_sta_fail = 0;         /* 连上了就重置退避 */
    }
}

/* 假的 DNS：把所有域名都解析到 192.168.4.1。
 * 手机连上热点后会自动探测联网状态（connectivitycheck 之类），
 * 探测失败就会弹"登录网络"提示，点一下直接进面板，省得手打 IP。 */
#if AP_CAPTIVE_PORTAL
static void dns_hijack_task(void *arg)
{
    int sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (sock < 0) { ESP_LOGW(TAG, "DNS 劫持：socket 失败"); vTaskDelete(NULL); return; }

    struct sockaddr_in srv = {
        .sin_family = AF_INET,
        .sin_port = htons(53),
        .sin_addr.s_addr = htonl(INADDR_ANY),
    };
    if (bind(sock, (struct sockaddr *)&srv, sizeof(srv)) < 0) {
        ESP_LOGW(TAG, "DNS 劫持：bind 失败");
        close(sock);
        vTaskDelete(NULL);
        return;
    }
    ESP_LOGI(TAG, "DNS 劫持已启动（所有域名 → 192.168.4.1）");

    uint8_t q[512], r[512];
    const uint8_t answer[] = {
        0xC0, 0x0C,             /* 名字指针，指回 question */
        0x00, 0x01,             /* TYPE A */
        0x00, 0x01,             /* CLASS IN */
        0x00, 0x00, 0x00, 0x3C, /* TTL 60s */
        0x00, 0x04,             /* RDLENGTH 4 */
        192, 168, 4, 1,
    };

    for (;;) {
        struct sockaddr_in from;
        socklen_t flen = sizeof(from);
        int n = recvfrom(sock, q, sizeof(q), 0, (struct sockaddr *)&from, &flen);
        if (n < 13) continue;

        memcpy(r, q, 12);
        r[2] = 0x81; r[3] = 0x80;          /* QR=1 标准应答 */
        r[6] = 0x00; r[7] = 0x01;          /* ANCOUNT=1 */
        r[8] = r[9] = r[10] = r[11] = 0;   /* NS/AR 清零 */
        int qlen = n - 12;
        if (qlen > (int)sizeof(r) - 12 - (int)sizeof(answer)) continue;
        memcpy(r + 12, q + 12, qlen);
        memcpy(r + 12 + qlen, answer, sizeof(answer));
        sendto(sock, r, 12 + qlen + sizeof(answer), 0, (struct sockaddr *)&from, flen);
    }
}
#endif /* AP_CAPTIVE_PORTAL */

static void wifi_init_apsta(void)
{
    nvs_flash_init();               /* 注意：土壤标定的 NVS 读写依赖它，必须先跑 */
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&cfg));

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL);

    wifi_config_t sta_cfg = {
        .sta = {
            .ssid = WIFI_SSID,
            .password = WIFI_PASS,
        },
    };
    wifi_config_t ap_cfg = {
        .ap = {
            .ssid = AP_SSID,
            .ssid_len = sizeof(AP_SSID) - 1,
            .password = AP_PASS,
            .channel = AP_CHANNEL,
            .max_connection = AP_MAX_CONN,
            .authmode = WIFI_AUTH_WPA2_PSK,
        },
    };

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &ap_cfg));
    ESP_ERROR_CHECK(esp_wifi_start());
    esp_wifi_set_ps(WIFI_PS_NONE);

    ESP_LOGI(TAG, "热点已开启：SSID=%s  密码=%s", AP_SSID, AP_PASS);
    ESP_LOGI(TAG, "管理界面: " PANEL_URL "（手机连 %s 后浏览器打开）", AP_SSID);
    ESP_LOGI(TAG, "同时连接外部 WiFi (SSID=%s) 供云端使用...", WIFI_SSID);

#if AP_CAPTIVE_PORTAL
    xTaskCreate(dns_hijack_task, "dns_hijack", 4096, NULL, 3, NULL);
    ESP_LOGI(TAG, "强制门户已启用：连上热点会自动弹面板");
#else
    ESP_LOGI(TAG, "强制门户已关闭：不会弹「登录 %s」，手动开浏览器输 " PANEL_URL, AP_SSID);
#endif
}

/* ============ 表情映射（表达层） ============ */
/* 映射逻辑本身在 components/express（纯逻辑，PC 上跑 host test：
 *   gcc -I components/express/include components/express/express.c \
 *       components/express/test/host/test_express.c -o _expresstest.exe
 * 这里只负责把全局读数喂进去。ARCHITECTURE §5.1 的 mood_idx 就是这个结果，
 * OLED / 微信 / Web 孪生共用，视图不许再自己写一套判断。 */
static bool g_lux_ok = false;   /* BH1750 读数是否可信 */

/* ============ 昼夜节律 + 呼吸灯 ============ */
/* 时间来源：**不用 NTP**。手机打开网页时会把自己的时间 POST 进来（settime），
 * 因为设备常年可能只连着 SmartPlant 热点、根本不通外网。
 * 没有时钟时（刚上电还没人开网页）就按"白天"处理，不会乱来。
 *
 * 日节律表（本地时间，TZ=CST-8）：
 *   00-05 夜（灯 0%）→ 05-08 日出（10%→60%）→ 08-17 白天（80% 上限）
 *   → 17-20 日落（80%→28%）→ 20-24 夜（0%）
 * 再叠一个 ±3%、40 秒周期的正弦，就是"呼吸"。 */
static bool g_light_auto = true;    /* 自动日光模式（关掉就可手动拖滑块） */
static int  g_day_phase  = 2;       /* 0夜 1日出 2白天 3日落 */

static bool clock_is_set(void)
{
    return time(NULL) > 1700000000;   /* 约 2023-11 之后才算同步过 */
}

static void clock_set_epoch(long long epoch)
{
    struct timeval tv = { .tv_sec = (time_t)epoch, .tv_usec = 0 };
    settimeofday(&tv, NULL);
    setenv("TZ", "CST-8", 1);         /* 中国标准时间，无夏令时 */
    tzset();
    struct tm tm;
    time_t now = time(NULL);
    localtime_r(&now, &tm);
    ESP_LOGI(TAG, "时钟已同步：%04d-%02d-%02d %02d:%02d",
             tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min);
}

/* 日节律：返回目标亮度百分比，并顺带给出昼夜阶段 */
static int day_curve_pct(int hour, int *phase)
{
    if (hour < 5 || hour >= 20) { *phase = 0; return 0; }        /* 夜 */
    if (hour < 8)  { *phase = 1; return 10 + (hour - 5) * 17; }  /* 日出 10→61% */
    if (hour < 17) { *phase = 2; return LIGHT_MAX_PCT; }         /* 白天满亮 */
    *phase = 3;                                                   /* 日落 69→28% */
    return LIGHT_MAX_PCT - (hour - 17) * 26;
}

/* 呼吸：±3%，40 秒一个来回 */
static int day_breathe(int base)
{
    if (base <= 0) return 0;
    int32_t t = (int32_t)(esp_timer_get_time() / 1000000);
    int w = (int)(3.0f * sinf((float)t * 6.2831853f / 40.0f));
    int v = base + w;
    if (v < 0) v = 0;
    if (v > LIGHT_MAX_PCT) v = LIGHT_MAX_PCT;
    return v;
}

/* ============ 交互记录（AI 决策 / 动作，给网页显示"双向交流"） ============ */
/* 最近 8 条事件，环形缓冲。为什么放固件而不是只打日志：
 * 日志刷屏看不过来，而且手机上没有串口。网页直接读这里最直观。 */
#define AI_LOG_N 8
typedef struct {
    int64_t ts_ms;
    char kind[10];
    char text[88];
} ai_event_t;

static ai_event_t s_ai_log[AI_LOG_N];
static int s_ai_head = 0;        /* 下一个写入位置 */
static uint32_t s_ai_total = 0;

static void ai_log_add(const char *kind, const char *text)
{
    ai_event_t *e = &s_ai_log[s_ai_head];
    e->ts_ms = esp_timer_get_time() / 1000;
    snprintf(e->kind, sizeof(e->kind), "%s", kind ? kind : "");
    /* 净化：AI 回复里可能带引号/换行，进 JSON 会炸 */
    const char *src = text ? text : "";
    size_t j = 0;
    for (size_t i = 0; src[i] && j < sizeof(e->text) - 1; i++) {
        char c = src[i];
        if (c == '"' || c == '\\') c = '\'';
        else if (c == '\n' || c == '\r' || c == '\t') c = ' ';
        else if ((unsigned char)c < 0x20) continue;
        e->text[j++] = c;
    }
    e->text[j] = 0;
    s_ai_head = (s_ai_head + 1) % AI_LOG_N;
    s_ai_total++;
}

/* 拼成给浏览器的 JSON：{"net":true,"events":[{"ago":12,"k":"AI","x":"…"}]} */
static size_t web_read_ai_log(char *buf, size_t cap)
{
    if (!buf || cap < 64) return 0;
    size_t n = 0;
    int count = (s_ai_total < AI_LOG_N) ? (int)s_ai_total : AI_LOG_N;
    int64_t now = esp_timer_get_time() / 1000;

    n += snprintf(buf + n, cap - n, "{\"net\":%s,\"events\":[",
                  wifi_connected ? "true" : "false");
    for (int i = 0; i < count && n < cap - 96; i++) {
        int idx = (s_ai_head - count + i + AI_LOG_N * 2) % AI_LOG_N;
        ai_event_t *e = &s_ai_log[idx];
        int ago = (int)((now - e->ts_ms) / 1000);
        if (ago < 0) ago = 0;
        n += snprintf(buf + n, cap - n, "%s{\"ago\":%d,\"k\":\"%s\",\"x\":\"%s\"}",
                      i ? "," : "", ago, e->kind, e->text);
    }
    n += snprintf(buf + n, cap - n, "]}");
    return n;
}

/* ============ 浇水状态（给 Web / OLED 共用） ============ */
/* 状态机本身在下面那个 2 秒循环里推进，这里只把"对外可读"的表述抽出来，
 * 免得 Web 和 OLED 各写一套字符串。 */
static const char *water_state_text(void)
{
    int64_t now_ms = esp_timer_get_time() / 1000;
    if (ws == WS_WATERING)   return "浇水进行中";
    if (ws == WS_SOAKING)    return "渗透等待中";
    if (g_pot_empty)         return "空盆（无植物）";   /* 最优先，别让人以为在正常待机 */
    if (now_ms < AUTO_WATER_ARM_MS) return "开机武装中";
    if (g_soil_thr_mv <= 0)  return "待机（未标定）";
    return "待机";
}

/* 距上次浇水多少秒；-1 = 本次开机后还没浇过（last_water_ms 初值是负数） */
static int water_ago_seconds(void)
{
    if (last_water_ms <= 0) return -1;
    int64_t now_ms = esp_timer_get_time() / 1000;
    int64_t d = (now_ms - last_water_ms) / 1000;
    return d < 0 ? 0 : (int)d;
}

/* ============ Web 管理界面回调 ============ */
/* 主程序是传感器/执行器的唯一 owner，Web 组件只通过这两个回调间接访问 */

static esp_err_t web_read_state(plant_snapshot_t *out)
{
    out->temp_c        = g_temp;
    out->humidity_pct  = g_hum;
    out->soil_mv       = g_soil_mv;
    out->lux           = g_lux;
    out->pump_on       = (gpio_get_level(PIN_PUMP) == 1);
    out->fan_on        = g_fan_on;
    out->light_pct     = g_light_pct;
    out->light_max_pct = LIGHT_MAX_PCT;   /* UI 用这个值设滑块上限，不写死在前端 */
    out->soil_thr_mv   = g_soil_thr_mv;   /* 0 = 未标定 → 自动浇水禁用 */
    out->soil_dry_mv   = g_soil_dry_mv;
    out->soil_wet_mv   = g_soil_wet_mv;
    out->lux_valid     = g_lux_ok;

    /* 表情：把读数喂给 express 组件（纯逻辑，已有 host test 覆盖边界） */
    express_input_t mi = {
        .temp_c      = g_temp,
        .hum_pct     = g_hum,
        .lux         = g_lux,
        .soil_mv     = g_soil_mv,
        .soil_thr_mv = g_soil_thr_mv,
        .light_pct   = g_light_pct,
        .lux_valid   = g_lux_ok,
        .fan_on      = g_fan_on,
    };
    express_mood_t mood = express_mood(&mi);
    out->mood_idx       = (int)mood;
    out->mood           = express_mood_text(mood);

    out->water_state    = water_state_text();
    out->water_ago_s    = water_ago_seconds();
    out->net_ok         = wifi_connected;

    /* 浇水进度：剩余秒数 / 总秒数（网页拿它画进度条和倒计时） */
    int64_t now_ms = esp_timer_get_time() / 1000;
    out->pump_left_s  = (g_pump_until_ms > now_ms)
                        ? (int)((g_pump_until_ms - now_ms + 999) / 1000) : 0;
    out->pump_total_s = g_pump_total_s;
    out->pot_empty    = g_pot_empty;

    /* 昼夜节律（呼吸灯）状态 */
    out->light_auto     = g_light_auto;
    out->day_phase      = g_day_phase;
    out->clock_ok       = clock_is_set();
    if (out->clock_ok) {
        struct tm tm;
        time_t now = time(NULL);
        localtime_r(&now, &tm);
        out->hour   = tm.tm_hour;
        out->minute = tm.tm_min;
    } else {
        out->hour   = -1;
        out->minute = -1;
    }
    return ESP_OK;
}

static esp_err_t web_do_action(const char *action, int value)
{
    if (strcmp(action, "light") == 0) {
        set_light_pct(value);       /* 限幅 + 实际值记录都在里面 */
        return ESP_OK;
    }
    if (strcmp(action, "fan") == 0) {
        return set_fan(value != 0);
    }
    if (strcmp(action, "auto") == 0) {          /* 自动日光开/关 */
        g_light_auto = (value != 0);
        ESP_LOGI(TAG, "自动日光：%s", g_light_auto ? "开（跟随日出日落）" : "关（手动滑块）");
        return ESP_OK;
    }
    if (strcmp(action, "settime") == 0) {       /* 手机把本地时间灌进来（epoch 秒） */
        if (value <= 1700000000) return ESP_ERR_INVALID_ARG;
        clock_set_epoch((long long)value);
        return ESP_OK;
    }
    if (strcmp(action, "cal_dry") == 0) {   /* 记下当前读数为"干" */
        return soil_cal_capture(true, g_soil_mv);
    }
    if (strcmp(action, "cal_wet") == 0) {   /* 记下当前读数为"湿" */
        return soil_cal_capture(false, g_soil_mv);
    }
    if (strcmp(action, "cal_clear") == 0) { /* 清掉标定 → 自动浇水禁用 */
        g_soil_dry_mv = g_soil_wet_mv = g_soil_thr_mv = 0;
        ESP_LOGW(TAG, "土壤标定已清除，自动浇水禁用");
        return soil_cal_save();
    }
    if (strcmp(action, "water") == 0) {
        /* 复用命令队列 → mqtt_cmd_task 走 execute_action（浇水 + 微信/小程序反馈） */
        char cmd[32];
        int sec = value;
        if (sec <= 0 || sec > 30) sec = 5;
        snprintf(cmd, sizeof(cmd), "WATER %d", sec);
        if (xQueueSend(cmd_queue, cmd, 0) != pdTRUE) {
            ESP_LOGW(TAG, "命令队列满，丢弃浇水请求");
            return ESP_ERR_TIMEOUT;
        }
        return ESP_OK;
    }
    return ESP_ERR_NOT_SUPPORTED;
}

static esp_err_t web_read_jpeg(const uint8_t **buf, size_t *len)
{
    return plant_cam_grab(buf, len);
}

static void web_give_back_jpeg(void)
{
    plant_cam_give_back();
}

static const webserver_backend_t s_web_backend = {
    .read_state     = web_read_state,
    .do_action      = web_do_action,
    .read_jpeg      = web_read_jpeg,
    .give_back_jpeg = web_give_back_jpeg,
    .read_ai_log    = web_read_ai_log,
};

/* ============ 主程序 ============ */
void app_main(void)
{
    /* 降噪：外网断开时 esp-tls / transport / mqtt 会每 10 秒刷一屏错误，
     * 把有用的应用日志全冲掉。这些失败本身会在网页"交互记录"里体现。 */
    esp_log_level_set("esp-tls", ESP_LOG_NONE);
    esp_log_level_set("transport_base", ESP_LOG_NONE);
    esp_log_level_set("HTTP_CLIENT", ESP_LOG_NONE);
    esp_log_level_set("mqtt_client", ESP_LOG_NONE);
    esp_log_level_set("wifi", ESP_LOG_WARN);
    /* I2C 总线 + 三设备 */
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_PORT,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &bus_handle));

    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = ADDR_SHT30,
        .scl_speed_hz = I2C_FREQ_HZ,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &sht30_dev));
    dev_cfg.device_address = ADDR_OLED;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &oled_dev));
    dev_cfg.device_address = ADDR_ADS1115;
    ESP_ERROR_CHECK(i2c_master_bus_add_device(bus_handle, &dev_cfg, &ads_dev));

    oled_init();

    /* 补光灯 PWM：PCA9685 组件，CH0 驱动 MOS → 灯带。失败不致命（没接好也能开机） */
    pca9685_config_t pwm_cfg = PCA9685_DEFAULT_CONFIG(bus_handle);
    if (pca9685_init(&pwm_cfg, &pwm) != ESP_OK) {
        ESP_LOGW(TAG, "PCA9685 初始化失败（地址 0x40？VCC 接 5V？），补光功能禁用");
        pwm = NULL;
    }

    /* 光照传感器：BH1750（地址 0x23，VCC 接 5V，ADDR 悬空/接地）。失败不致命 */
    bh1750_config_t lux_cfg = BH1750_DEFAULT_CONFIG(bus_handle);
    if (bh1750_init(&lux_cfg, &bh1750) != ESP_OK) {
        ESP_LOGW(TAG, "BH1750 初始化失败（地址 0x23？VCC 接 5V？ADDR 悬空？），光照功能禁用");
        bh1750 = NULL;
    }

    /* 泵 GPIO：输出，默认关（低电平） */
    gpio_config_t pump_cfg = {
        .pin_bit_mask = (1ULL << PIN_PUMP),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&pump_cfg));
    gpio_set_level(PIN_PUMP, 0);

    /* 开机扫描一次 I2C 总线，打印所有设备（排查接线用） */
    ESP_LOGI(TAG, "开机扫描 I2C 设备...");
    for (int addr = 1; addr < 127; addr++) {
        if (i2c_master_probe(bus_handle, (uint16_t)addr, 50) == ESP_OK) {
            ESP_LOGI(TAG, "  发现设备 0x%02X", addr);
        }
    }
    ESP_LOGI(TAG, "扫描完成，期望看到 0x23(BH1750) 0x3C(OLED) 0x40(PCA9685) 0x44(SHT30) 0x48(ADS1115)");

    /* 摄像头（OV3660）：需要 PSRAM 做帧缓冲；失败不致命，其他功能照跑 */
    if (plant_cam_start() == ESP_OK) {
        plant_cam_selftest();   /* 取一帧验证出图，日志里能看到 JPEG 字节数 */
    } else {
        ESP_LOGW(TAG, "摄像头未就绪，视觉功能禁用（其余功能不受影响）");
    }

    wifi_init_apsta();   /* 开自己的热点 SmartPlant + 连外部 WiFi（双模） */

    /* 读回上次的土壤标定（必须在 nvs_flash_init 之后，wifi_init_apsta 里做的） */
    soil_cal_load();
    pot_state_load();

    /* 双向控制：命令队列 + MQTT 连接 + 命令处理任务 */
    cmd_queue = xQueueCreate(8, 256);
    mqtt_app_start();
    xTaskCreate(mqtt_cmd_task, "mqtt_cmd", 16384, NULL, 5, NULL);

    xTaskCreate(ai_agent_task, "ai_agent", 16384, NULL, 5, NULL);  /* AI 决策任务（大栈跑 TLS） */

    /* Web 管理界面：手机/电脑连同一热点，浏览器打开 http://<ESP32-IP>/ */
    webserver_config_t web_cfg = { .port = 80, .backend = &s_web_backend };
    if (webserver_start(&web_cfg) != ESP_OK) {
        ESP_LOGW(TAG, "Web 管理界面启动失败");
    }

    ESP_LOGI(TAG, "P0 auto-water loop start, threshold=%ld mV（0=未标定，自动浇水禁用）",
             (long)g_soil_thr_mv);

    while (1) {
        /* 0. 连上 WiFi 后，发一次"花盆上线"到微信 */
        if (wifi_connected && !wecom_boot_sent) {
            wecom_send_async("主人，花盆上线啦！");
            wecom_boot_sent = true;
        }

        /* 1. 读传感器 */
        float t = 0.0f, h = 0.0f;
        esp_err_t err_sht = sht30_read(&t, &h);
        int16_t soil_raw = 0;
        esp_err_t err_soil = ads1115_read_raw(&soil_raw);
        int soil_mv = soil_raw * 4096 / 32768;   /* ±4.096V -> mV */
        float lux = 0.0f;
        /* BH1750 没接好时句柄为 NULL，直接判空跳过——否则每 2 秒刷一条
         * "bh1750_read_lux: null arg"，把有用的日志淹掉。 */
        esp_err_t err_lux = bh1750 ? bh1750_read_lux(bh1750, &lux) : ESP_ERR_INVALID_STATE;
        g_temp = t; g_hum = h; g_soil_mv = soil_mv; g_lux = lux;   /* 存最新值给 AI 任务用 */
        g_lux_ok = (err_lux == ESP_OK);   /* 光照不可信时，表情不要判"缺光" */

        /* 1.4 每 60 秒上报一次数据到巴法云（小程序里能看到实时值） */
        static int mqtt_report_cnt = 0;
        if (mqtt_connected && (++mqtt_report_cnt % 30) == 0) {
            char report[128];
            int t_deg = (int)(t + 0.5f), h_pct = (int)(h + 0.5f);
            snprintf(report, sizeof(report), "温度%d度 湿度%d%% 土壤%d mV 光照%.0f lx", t_deg, h_pct, soil_mv, lux);
            esp_mqtt_client_publish(mqtt_client, BEMFA_TOPIC_UP, report, 0, 0, 0);
        }

        /* 1.5 I2C 故障恢复：连续多次都失败 → 总线卡住了，重置一次 */
        static int i2c_fail_count = 0;
        if (err_sht != ESP_OK && err_soil != ESP_OK) {
            if (++i2c_fail_count >= 5) {
                ESP_LOGW(TAG, "I2C 连续失败，重置总线恢复");
                i2c_master_bus_reset(bus_handle);
                i2c_fail_count = 0;
            }
        } else {
            i2c_fail_count = 0;
        }

        /* ===== 1.55 昼夜节律呼吸灯：自动日光模式下调 CH4 =====
         * 手动模式下完全不碰，滑块说了算。 */
        if (g_light_auto && clock_is_set() && pwm) {
            struct tm tm;
            time_t now = time(NULL);
            localtime_r(&now, &tm);
            int phase = g_day_phase;
            int target = day_breathe(day_curve_pct(tm.tm_hour, &phase));
            g_day_phase = phase;
            if (abs(target - g_light_pct) >= 2) {
                set_light_pct(target);   /* 里面会限幅 + 节流日志 */
            }
        }

        /* ===== 1.6 环境控制器（care_env 组件）：干跑，只打日志 =====
         * 只在"决策变化"时打一行，避免每 2 秒刷屏。 */
        static bool env_fan = false;
        if (err_sht == ESP_OK) {
            float vpd = care_vpd_kpa(t, h);
            env_reason_t why = ENV_REASON_NONE;
            bool want = care_env_decide_fan(&s_env_cfg, env_fan, t, h, &why);
            if (want != env_fan) {
                ESP_LOGI(TAG, "[env%s] 风扇 %s（%s）T=%.1fC H=%.1f%% VPD=%.2fkPa",
                         ENV_DRY_RUN ? "干跑" : "", want ? "→开" : "→关",
                         care_env_reason_str(why), t, h, vpd);
#if !ENV_DRY_RUN
                set_fan(want);
#endif
                env_fan = want;
            }
        }

        /* 2. 浇水状态机 */
        int64_t now_ms = esp_timer_get_time() / 1000;
        const char *status = "OK";

        switch (ws) {
            case WS_IDLE: {
                /* 空盆：没有植物可浇，任何自动浇水都是浪费（还可能泡坏传感器） */
                if (g_pot_empty) {
                    dry_cnt = 0;
                    status = "EMPTY";
                    break;
                }
                /* 开机 60 秒内不自动浇水：否则每次重启/OTA 都浇一次，泵还空转 */
                if (now_ms < AUTO_WATER_ARM_MS) {
                    dry_cnt = 0;
                    status = "ARMING";
                    break;
                }

                bool is_dry = (err_soil == ESP_OK && g_soil_thr_mv > 0 &&
                               soil_mv > g_soil_thr_mv);
                /* 连续 DRY_CONFIRM_SAMPLES 次都干才动手，滤掉单次噪声 */
                dry_cnt = is_dry ? (dry_cnt + 1) : 0;

                if (dry_cnt >= DRY_CONFIRM_SAMPLES &&
                    (now_ms - last_water_ms) >= MIN_WATER_INTERVAL_MS) {
                    gpio_set_level(PIN_PUMP, 1);
                    pump_on = true;
                    g_pump_total_s  = WATER_DURATION_MS / 1000;
                    g_pump_until_ms = now_ms + WATER_DURATION_MS;
                    ws = WS_WATERING;
                    ws_time = now_ms;
                    dry_cnt = 0;
                    ESP_LOGI(TAG, "土壤干(%d mV, 连续%d次) -> 浇水 %d 秒",
                             soil_mv, DRY_CONFIRM_SAMPLES, WATER_DURATION_MS / 1000);
                }
                if (is_dry) status = "DRY";
                break;
            }

            case WS_WATERING:
                if (now_ms - ws_time >= WATER_DURATION_MS) {
                    gpio_set_level(PIN_PUMP, 0);
                    pump_on = false;
                    last_water_ms = now_ms;
                    g_pump_until_ms = 0;
                    ws = WS_SOAKING;
                    ws_time = now_ms;
                    ESP_LOGI(TAG, "浇水完成，等待渗透 30 秒");
                }
                status = "WATERING";
                break;

            case WS_SOAKING:
                if (now_ms - ws_time >= SOAK_TIME_MS) {
                    ws = WS_IDLE;
                    ESP_LOGI(TAG, "回到待机");
                }
                status = "SOAKING";
                break;
        }

        /* 3. OLED 显示 */
        oled_clear();
        char line[22];
        if (err_sht == ESP_OK) {
            int t10 = (int)(t * 10 + 0.5f), h10 = (int)(h * 10 + 0.5f);
            snprintf(line, sizeof(line), "TEMP %d.%d C", t10 / 10, t10 % 10);
            oled_string(0, 0, line);
            snprintf(line, sizeof(line), "HUM  %d.%d %%", h10 / 10, h10 % 10);
            oled_string(0, 1, line);
        } else {
            oled_string(0, 1, "SHT30 ERR");
        }

        if (err_soil == ESP_OK) {
            snprintf(line, sizeof(line), "SOIL %dmV", soil_mv);
            oled_string(0, 2, line);
            ESP_LOGI(TAG, "soil=%d mV (阈值 %ld) 状态=%s 泵=%s",
                     soil_mv, (long)g_soil_thr_mv, status, pump_on ? "ON" : "OFF");
        } else {
            oled_string(0, 2, "SOIL ERR");
        }
        oled_string(0, 3, status);

        if (err_lux == ESP_OK) {
            snprintf(line, sizeof(line), "LUX %.0f lx", lux);
            oled_string(0, 4, line);
        } else {
            oled_string(0, 4, "LUX ERR");
        }

        oled_flush();
        vTaskDelay(pdMS_TO_TICKS(2000));
    }
}
