#include <string.h>
#include <stdlib.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_http_server.h"
#include "webserver.h"

static const char *TAG = "webserver";

/* index.html 由 CMake EMBED_FILES 嵌进固件 */
extern const uint8_t index_html_start[] asm("_binary_index_html_start");
extern const uint8_t index_html_end[]   asm("_binary_index_html_end");

static const webserver_backend_t *s_backend = NULL;

/* ===== CORS =====
 * 前端已独立部署（不再编进固件），对 /api 的请求是**跨域**的。
 * 不加这个头浏览器会拦掉响应，前端拿不到任何数据。
 * 只有只读状态 + 几个 GET 动作，局域网家用设备，放开 * 可接受。 */
static void add_cors(httpd_req_t *req)
{
    httpd_resp_set_hdr(req, "Access-Control-Allow-Origin", "*");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Methods", "GET, OPTIONS");
    httpd_resp_set_hdr(req, "Access-Control-Allow-Headers", "Content-Type");
}

/* 预检：现在全是简单 GET 不触发，留着，前端以后加自定义头就不用改固件 */
static esp_err_t options_handler(httpd_req_t *req)
{
    add_cors(req);
    httpd_resp_set_status(req, "204 No Content");
    return httpd_resp_send(req, NULL, 0);
}

/* GET / → 内置的兜底页面（正式前端在工程根目录 web/） */
static esp_err_t index_handler(httpd_req_t *req)
{
    add_cors(req);
    const size_t len = (size_t)(index_html_end - index_html_start);
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    httpd_resp_send(req, (const char *)index_html_start, len);
    return ESP_OK;
}

/* GET /api/state → 传感器/执行器状态 JSON */
static esp_err_t state_handler(httpd_req_t *req)
{
    add_cors(req);
    plant_snapshot_t s = {0};
    if (!s_backend || s_backend->read_state(&s) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "read state failed");
        return ESP_FAIL;
    }

    char buf[448];
    snprintf(buf, sizeof(buf),
        "{\"temp\":%.1f,\"hum\":%.1f,\"soil\":%d,\"lux\":%.0f,"
        "\"pump\":%s,\"fan\":%s,\"light\":%d,\"light_max\":%d,"
        "\"thr\":%d,\"dry\":%d,\"wet\":%d,"
        "\"mood_idx\":%d,\"mood\":\"%s\",\"lux_ok\":%s,"
        "\"ws\":\"%s\",\"water_ago\":%d,"
        "\"auto\":%s,\"phase\":%d,\"clock_ok\":%s,\"hour\":%d,\"min\":%d,"
        "\"net\":%s,\"pump_left\":%d,\"pump_total\":%d,\"pot_empty\":%s}",
        s.temp_c, s.humidity_pct, s.soil_mv, s.lux,
        s.pump_on ? "true" : "false", s.fan_on ? "true" : "false",
        s.light_pct, s.light_max_pct,
        s.soil_thr_mv, s.soil_dry_mv, s.soil_wet_mv,
        s.mood_idx, s.mood ? s.mood : "", s.lux_valid ? "true" : "false",
        s.water_state ? s.water_state : "", s.water_ago_s,
        s.light_auto ? "true" : "false", s.day_phase,
        s.clock_ok ? "true" : "false", s.hour, s.minute,
        s.net_ok ? "true" : "false", s.pump_left_s, s.pump_total_s,
        s.pot_empty ? "true" : "false");

    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

/* GET /api/action?action=water|light|fan|cal_dry|cal_wet|cal_clear&value=N → 执行动作 */
static esp_err_t action_handler(httpd_req_t *req)
{
    add_cors(req);
    char query[128] = {0};
    char action[16] = {0};
    char val[16] = {0};

    if (httpd_req_get_url_query_str(req, query, sizeof(query)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "missing query");
        return ESP_FAIL;
    }
    if (httpd_query_key_value(query, "action", action, sizeof(action)) != ESP_OK ||
        httpd_query_key_value(query, "value", val, sizeof(val)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "need action & value");
        return ESP_FAIL;
    }

    int value = atoi(val);
    if (!s_backend || s_backend->do_action(action, value) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "bad action");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* 摄像头不可用时的响应。
 * 注意：esp_http_server.h 只定义到 HTTPD_500_INTERNAL_SERVER_ERROR，
 * 没有 503 这个宏（用它会编译失败），所以状态行得用字符串设置。 */
static esp_err_t send_unavailable(httpd_req_t *req, const char *why)
{
    add_cors(req);
    httpd_resp_set_status(req, "503 Service Unavailable");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    return httpd_resp_sendstr(req, why);
}

/* GET /api/snapshot → 一帧 JPEG（摄像头不可用时 503） */
static esp_err_t snapshot_handler(httpd_req_t *req)
{
    add_cors(req);
    if (!s_backend || !s_backend->read_jpeg) {
        return send_unavailable(req, "camera not available");
    }

    const uint8_t *jpg = NULL;
    size_t len = 0;
    if (s_backend->read_jpeg(&jpg, &len) != ESP_OK || !jpg || len == 0) {
        return send_unavailable(req, "no frame");
    }

    httpd_resp_set_type(req, "image/jpeg");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    esp_err_t err = httpd_resp_send(req, (const char *)jpg, len);

    if (s_backend->give_back_jpeg) s_backend->give_back_jpeg();   /* 归还帧缓冲 */
    return err;
}

/* 404 统一 302 到面板：captive portal 的落地页。
 * 处理函数签名固定是 (req, err)，err 用不上。 */
static esp_err_t portal_redirect_handler(httpd_req_t *req, httpd_err_code_t err)
{
    (void)err;
    httpd_resp_set_status(req, "302 Found");
    httpd_resp_set_hdr(req, "Location", "http://192.168.4.1/");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    return httpd_resp_send(req, "redirect", HTTPD_RESP_USE_STRLEN);
}

/* GET /api/ai → 最近的 AI/动作事件（网页上那个"双向交流"列表） */
static esp_err_t ai_handler(httpd_req_t *req)
{
    add_cors(req);
    if (!s_backend || !s_backend->read_ai_log) {
        return send_unavailable(req, "ai log not available");
    }
    char buf[1024];
    size_t n = s_backend->read_ai_log(buf, sizeof(buf) - 1);
    if (n == 0 || n >= sizeof(buf) - 1) {
        return send_unavailable(req, "ai log empty");
    }
    buf[n] = 0;
    httpd_resp_set_type(req, "application/json; charset=utf-8");
    httpd_resp_set_hdr(req, "Cache-Control", "no-store");
    httpd_resp_sendstr(req, buf);
    return ESP_OK;
}

esp_err_t webserver_start(const webserver_config_t *cfg)
{
    ESP_RETURN_ON_FALSE(cfg && cfg->backend, ESP_ERR_INVALID_ARG, TAG, "null arg");
    s_backend = cfg->backend;

    httpd_config_t hcfg = HTTPD_DEFAULT_CONFIG();
    hcfg.server_port = cfg->port ? cfg->port : 80;
    hcfg.max_uri_handlers = 8;

    /* —— 手机端"慢"的三个原因，都在这里治 ——
     * 1) 原来没开 keep-alive：网页每 2 秒轮询两个接口，每次都新建 TCP 连接，
     *    握手 + 慢启动把 2.4G AP 的带宽吃光。开了以后连接复用，体感差别很大。
     * 2) max_open_sockets 只有 4，而浏览器同域会并行开 6 个连接 → 排队等待。
     *    现在 LWIP 上限是 16，给到 6（MQTT 1 + TLS 2 + DNS 1 还有余量）。
     * 3) lru_purge：手机切后台时旧连接不释放，会占满池子；让它自动回收。 */
    hcfg.keep_alive_enable = true;
    hcfg.max_open_sockets  = 6;
    hcfg.lru_purge_enable  = true;

    httpd_handle_t server = NULL;
    ESP_RETURN_ON_ERROR(httpd_start(&server, &hcfg), TAG, "httpd_start");

    httpd_uri_t uris[] = {
        { .uri = "/",             .method = HTTP_GET, .handler = index_handler,    .user_ctx = NULL },
        { .uri = "/api/state",    .method = HTTP_GET, .handler = state_handler,    .user_ctx = NULL },
        { .uri = "/api/action",   .method = HTTP_GET, .handler = action_handler,   .user_ctx = NULL },
        { .uri = "/api/snapshot", .method = HTTP_GET, .handler = snapshot_handler, .user_ctx = NULL },
        { .uri = "/api/ai",       .method = HTTP_GET, .handler = ai_handler,       .user_ctx = NULL },
        { .uri = "/api/*",        .method = HTTP_OPTIONS, .handler = options_handler, .user_ctx = NULL },
    };
    for (size_t i = 0; i < sizeof(uris) / sizeof(uris[0]); i++) {
        ESP_RETURN_ON_ERROR(httpd_register_uri_handler(server, &uris[i]), TAG, "register %s", uris[i].uri);
    }

    /* 手机连上热点后会探测联网（connectivitycheck.gstatic.com 之类）。
     * 任何未注册的路径都 302 回面板 → 系统自动弹出"登录网络"，点一下就是管理界面，
     * 不用手打 IP。这就是简易 captive portal。 */
    ESP_RETURN_ON_ERROR(httpd_register_err_handler(server, HTTPD_404_NOT_FOUND, portal_redirect_handler),
                        TAG, "register 404 handler");

    ESP_LOGI(TAG, "Web 管理界面已启动，端口 %d（已开 CORS，供独立前端跨域读取）", hcfg.server_port);
    return ESP_OK;
}
