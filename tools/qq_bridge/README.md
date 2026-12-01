# QQ 双向桥（PC 上跑）

目的：**在 QQ 里跟花盆说话、让花盆主动找你**，替掉"巴法云后台 + 企业微信"两套手动流程。

```
固件 ──MQTT──> 巴法云 <──MQTT──> bridge.py <──OneBot WS/HTTP──> NapCat <──> 你的 QQ
```

**固件一行都不用改**——它本来就在 MQTT 上收指令（`esp32smartplant`）、推消息（`esp32smartplant/up`）。

---

## 一、装 NapCat（QQ 侧）

| 步骤 | 说明 |
|---|---|
| 1 | 下载 [NapCat](https://github.com/NapNeko/NapCatQQ/releases)（或 Docker 版） |
| 2 | 启动后打开 WebUI（默认 `http://127.0.0.1:6099`），**用一个小号 QQ 扫码登录** |
| 3 | 在 WebUI → 网络配置里开 **HTTP 服务端**（默认 3000）和 **正向 WebSocket**（默认 3001） |
| 4 | 记下 token（如果设了） |

> ⚠️ 用**小号**。QQ 的协议机器人不是官方支持的，风控会封号；小号封了不心疼。
> 微信个人号方案（wxauto / Gewechat）封号概率更高，我不建议。

## 二、装依赖并配置

```powershell
pip install paho-mqtt requests websocket-client
```

打开 `bridge.py`，改顶部 4 个值：

```python
BEMFA_KEY = "巴法云控制台私钥"
NAPCAT_HTTP  = "http://127.0.0.1:3000"
NAPCAT_TOKEN = ""            # 没设就留空
MY_QQ = 你的QQ号             # 只理这个号
```

运行：

```powershell
cd tools\qq_bridge
python bridge.py
```

## 三、能说什么

| 你在 QQ 里说 | 桥转发给固件 | 效果 |
|---|---|---|
| `浇水 5` | `WATER 5` | 手动浇 5 秒 |
| `浇水` | `WATER 5` | 默认 5 秒 |
| `亮度 60` | `LIGHT 60` | 补光 60%（固件封顶 80%） |
| `开风扇` / `关风扇` | `FAN 1` / `FAN 0` | 风扇 |
| `空盆` | `POT 1` | 切空盆：自动浇水 + AI 停 |
| `有植物了` | `POT 0` | 开始照顾 |
| `状态` | （本地回答） | 提示你开网页看 |

固件主动推的消息（AI 决策、浇水完成、上线）会自动转成 QQ 消息发给你。

## 四、还没做完的部分（重要）

`bridge.py` 里**收 QQ 消息那条路还是空缺**（`poll_qq()` 只打了警告）。

原因：OneBot 的 HTTP 模式**只能发不能收**，收消息必须用 **正向 WebSocket**。补法：

```python
import websocket, json

def on_ws_message(ws, raw):
    ev = json.loads(raw)
    if ev.get("post_type") != "message":
        return
    if ev.get("user_id") != MY_QQ:      # 只理自己
        return
    cmd_from_qq(ev.get("raw_message", ""))

ws = websocket.WebSocketApp(
    f"ws://127.0.0.1:3001/?access_token={NAPCAT_TOKEN}",
    on_message=on_ws_message)
ws.run_forever()
```

把 `poll_qq()` 换成这段就行。**我没法在这儿验证**（沙箱连不上外网、也没有 QQ 号），所以留成明确 TODO，而不是假装能跑。

## 五、比企业微信好在哪

| | 企业微信 | 这个桥 |
|---|---|---|
| 要企业号 | 要 | 不要 |
| 双向对话 | 要自建应用 + 公网回调 | **QQ 里直接说** |
| 手机上看 | 要装企业微信 | 现成的 QQ |
| 风险 | 无 | 小号有封号风险 |

## 六、如果不想折腾 QQ

退一步的最简方案：**网页上直接对话**。固件已经有 `/api/action`，加一个 `/api/ask?q=...`
让固件转给 DeepSeek 回答就行——不用任何第三方账号。要的话我来加。
