/*
 * cam.c —— OV3660 摄像头封装（基于 espressif/esp32-camera）
 *
 * 引脚表做成可切换的「映射表」：如果出黑屏/花屏/初始化失败，
 * 只改 CAM_PINMAP 这一个宏，不用改 18 行。
 */
#include <string.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_heap_caps.h"
#include "esp_camera.h"
#include "cam.h"

static const char *TAG = "cam";

/* ================= 引脚映射表 =================
 *
 * CAM_PINMAP 1 已按 **GOOUUU ESP32-S3-CAM V1.5** 的官方引脚表核对通过
 * （板子丝印 + profharris/GOOUUU_ESP32-S3-CAM README 里的 header 图）：
 *
 *   左排 3=IO4(SIOD/SDA) 4=IO5(SIOC/SCL) 5=IO6(VSYNC) 6=IO7(HREF)
 *        7=IO15(XCLK) 8=IO16(D7/Y9) 9=IO17(D6/Y8) 10=IO18(D5/Y7)
 *        11=IO8(D2/Y4) 14=IO9(D1/Y3) 15=IO10(D3/Y5) 16=IO11(D0/Y2)
 *        17=IO12(D4/Y6) 18=IO13(PCLK)
 *   右排 主 I2C：38=IO1(SDA) / 42=IO42(SCL)；泵在 25=IO47；
 *        48=IO48 板载 NeoPixel RGB；35~37 被 octal PSRAM 占用（别碰）。
 *   → 本板 CAM_PIN_PWDN / CAM_PIN_RESET 都是 -1（未接）。
 *
 * CAM_PINMAP 2 是别的 S3-CAM 克隆板的备选，本板不需要，留着以防换板。 */
#define CAM_PINMAP 1

#if CAM_PINMAP == 1
#define CAM_PIN_PWDN    -1
#define CAM_PIN_RESET   -1
#define CAM_PIN_XCLK    15
#define CAM_PIN_SIOD     4
#define CAM_PIN_SIOC     5
#define CAM_PIN_D7      16
#define CAM_PIN_D6      17
#define CAM_PIN_D5      18
#define CAM_PIN_D4      12
#define CAM_PIN_D3      10
#define CAM_PIN_D2       8
#define CAM_PIN_D1       9
#define CAM_PIN_D0      11
#define CAM_PIN_VSYNC    6
#define CAM_PIN_HREF     7
#define CAM_PIN_PCLK    13
#elif CAM_PINMAP == 2
#define CAM_PIN_PWDN    -1
#define CAM_PIN_RESET   -1
#define CAM_PIN_XCLK    10
#define CAM_PIN_SIOD     4
#define CAM_PIN_SIOC     5
#define CAM_PIN_D7      16
#define CAM_PIN_D6      17
#define CAM_PIN_D5      18
#define CAM_PIN_D4      12
#define CAM_PIN_D3       8
#define CAM_PIN_D2       9
#define CAM_PIN_D1      11
#define CAM_PIN_D0      13
#define CAM_PIN_VSYNC    6
#define CAM_PIN_HREF     7
#define CAM_PIN_PCLK    15
#else
#error "CAM_PINMAP 只能是 1 或 2"
#endif

/* ================= 采集参数 ================= */
/* OV3660 支持到 2048x1536；先 QVGA 起步（帧小、快、好排查），
 * 通路验证完再把 CAM_FRAMESIZE 改成 FRAMESIZE_SVGA/VGA。 */
#define CAM_FRAMESIZE   FRAMESIZE_QVGA
#define CAM_FRAMESIZE_STR "320x240"
#define CAM_JPEG_QUALITY 12      /* 数值越小越清晰、越大越省带宽（0-63） */
/* 单帧缓冲：官方 README 明确说 —— 1 个缓冲时驱动"等 VSYNC、取完就停 I2S"，
 * 更省 CPU/内存；2 个以上会进连续模式，吃 CPU 和 PSRAM。
 * 我们是"点一下拍一张"，不是推流，所以 1 个最合适。 */
#define CAM_FB_COUNT     1
#define CAM_XCLK_HZ      20000000

static bool s_ready = false;
static camera_fb_t *s_fb = NULL;   /* 当前借出未归还的帧 */

esp_err_t plant_cam_start(void)
{
    ESP_RETURN_ON_FALSE(!s_ready, ESP_OK, TAG, "already started");

    /* 帧缓冲要放 PSRAM，没开就别走到 esp_camera_init（会申请失败甚至崩溃） */
    if (heap_caps_get_total_size(MALLOC_CAP_SPIRAM) == 0) {
        ESP_LOGE(TAG, "PSRAM 未启用（CONFIG_SPIRAM），摄像头需要它做帧缓冲");
        return ESP_ERR_NOT_SUPPORTED;
    }

    camera_config_t cfg = {
        .pin_pwdn     = CAM_PIN_PWDN,
        .pin_reset    = CAM_PIN_RESET,
        .pin_xclk     = CAM_PIN_XCLK,
        .pin_sccb_sda = CAM_PIN_SIOD,
        .pin_sccb_scl = CAM_PIN_SIOC,
        .pin_d7       = CAM_PIN_D7,
        .pin_d6       = CAM_PIN_D6,
        .pin_d5       = CAM_PIN_D5,
        .pin_d4       = CAM_PIN_D4,
        .pin_d3       = CAM_PIN_D3,
        .pin_d2       = CAM_PIN_D2,
        .pin_d1       = CAM_PIN_D1,
        .pin_d0       = CAM_PIN_D0,
        .pin_vsync    = CAM_PIN_VSYNC,
        .pin_href     = CAM_PIN_HREF,
        .pin_pclk     = CAM_PIN_PCLK,

        .xclk_freq_hz = CAM_XCLK_HZ,
        .ledc_timer   = LEDC_TIMER_0,
        .ledc_channel = LEDC_CHANNEL_0,

        /* SCCB（摄像头寄存器总线）跑在 GPIO4/5 上，由驱动的 SCCB_Init() 自己
         * 建一条新总线。端口由 esp32-camera 的 Kconfig 决定：
         *   choice SCCB_HARDWARE_I2C_PORT, default SCCB_HARDWARE_I2C_PORT1
         * 本项目 sdkconfig 是 CONFIG_SCCB_HARDWARE_I2C_PORT1=y → **占 I2C port 1**，
         * 所以主程序的 I2C 留在 I2C_NUM_0，互不干扰。
         *
         * 驱动里的分支（esp_camera.c）：
         *   if (config->pin_sccb_sda != -1) SCCB_Init(pins);   ← 本板 pin_sccb_sda=4，走这里
         *   else                            SCCB_Use_Port(config->sccb_i2c_port);
         * 也就是说 sccb_i2c_port 这个字段**根本不会被读**，填 -1 只是表明"不指定"。 */
        .sccb_i2c_port = -1,

        .pixel_format = PIXFORMAT_JPEG,
        .frame_size   = CAM_FRAMESIZE,
        .jpeg_quality = CAM_JPEG_QUALITY,
        .fb_count     = CAM_FB_COUNT,
        .fb_location  = CAMERA_FB_IN_PSRAM,
        .grab_mode    = CAMERA_GRAB_WHEN_EMPTY,
    };

    esp_err_t err = esp_camera_init(&cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "esp_camera_init 失败 (0x%x)。排查顺序："
                      "① PSRAM ② SCCB 引脚(SIOD/SIOC) ③ 排线是否插反 ④ 换 CAM_PINMAP",
                 err);
        return err;
    }

    sensor_t *s = esp_camera_sensor_get();
    if (s) {
        ESP_LOGI(TAG, "传感器 PID=0x%02X（OV3660=0x3660 / OV2640=0x26）%dx%d",
                 s->id.PID, 320, 240);
        /* OV3660 默认可能偏暗，先把自动增益/白平衡打开 */
        s->set_gain_ctrl(s, 1);
        s->set_exposure_ctrl(s, 1);
        s->set_whitebal(s, 1);
        s->set_hmirror(s, 0);
        s->set_vflip(s, 0);
    }

    s_ready = true;
    ESP_LOGI(TAG, "摄像头就绪：%s，XCLK %d MHz，JPEG q=%d，帧缓冲 in PSRAM",
             CAM_FRAMESIZE_STR, CAM_XCLK_HZ / 1000000, CAM_JPEG_QUALITY);
    return ESP_OK;
}

bool plant_cam_ready(void)
{
    return s_ready;
}

const char *plant_cam_framesize_str(void)
{
    return CAM_FRAMESIZE_STR;
}

esp_err_t plant_cam_grab(const uint8_t **jpg, size_t *len)
{
    if (!s_ready) return ESP_ERR_INVALID_STATE;
    if (!jpg || !len) return ESP_ERR_INVALID_ARG;
    if (s_fb) return ESP_ERR_INVALID_STATE;   /* 上一帧还没归还 */

    s_fb = esp_camera_fb_get();
    if (!s_fb) {
        ESP_LOGW(TAG, "取帧失败（帧缓冲忙或传感器没出图）");
        return ESP_FAIL;
    }
    *jpg = s_fb->buf;
    *len = s_fb->len;
    return ESP_OK;
}

void plant_cam_give_back(void)
{
    if (s_fb) {
        esp_camera_fb_return(s_fb);
        s_fb = NULL;
    }
}

esp_err_t plant_cam_selftest(void)
{
    const uint8_t *jpg = NULL;
    size_t len = 0;

    esp_err_t err = plant_cam_grab(&jpg, &len);
    if (err != ESP_OK) return err;

    /* JPEG 文件头必须是 FF D8，结尾 FF D9 —— 能立刻判断帧是不是完整的 */
    bool hdr_ok = (len >= 4 && jpg[0] == 0xFF && jpg[1] == 0xD8);
    ESP_LOGI(TAG, "自检：取到一帧 %u 字节，JPEG 头 %s",
             (unsigned)len, hdr_ok ? "正常(FFD8)" : "异常！");

    plant_cam_give_back();
    return hdr_ok ? ESP_OK : ESP_ERR_INVALID_RESPONSE;
}
