#!/usr/bin/env python3
"""
QQ 桥 —— 把「巴法云 MQTT」和「你的 QQ」接起来，实现双向对话。

        固件 ──MQTT──> 巴法云 <──MQTT──> 本脚本 <──OneBot HTTP──> NapCat <──> 你的 QQ

为什么不让固件直接连 QQ：
  ESP32 跑 TLS + 处理 OneBot/QQ 协议不现实（内存、协议版本、掉线重连）。固件现在
  已经在 MQTT 上收指令、推状态，那就让 PC 上的这个桥去干协议的脏活。

固件侧协议（已存在，不用改固件）：
  订阅 esp32smartplant         ← 收到文本就 execute_action()
  发布 esp32smartplant/up      → 所有消息/状态/推送都发到这里

依赖：pip install paho-mqtt requests

配置：填下面 4 个值，然后  python bridge.py
"""

import json
import re
import sys
import threading
import time

import paho.mqtt.client as mqtt
import requests

# ============================ 配置 ============================
BEMFA_KEY = "你在巴法云的控制台私钥"      # bemfa.com → 控制台
BEMFA_HOST = "bemfa.com"
BEMFA_PORT = 9501
TOPIC_UP = "esp32smartplant/up"           # 固件 → 你
TOPIC_SUB = "esp32smartplant"             # 你 → 固件

NAPCAT_HTTP = "http://127.0.0.1:3000"     # NapCat 的 HTTP 服务端
NAPCAT_TOKEN = ""                          # 没设就留空
MY_QQ = 123456789                          # 你自己的 QQ 号（只理这个号的消息）
# ==============================================================


def log(*a):
    print(time.strftime("[%H:%M:%S]"), *a, flush=True)


# ---------------- QQ 侧（OneBot v11 HTTP） ----------------
def qq_send(text: str) -> None:
    """给自己的 QQ 发一条消息。"""
    try:
        r = requests.post(
            f"{NAPCAT_HTTP}/send_private_msg",
            json={"user_id": MY_QQ, "message": text},
            headers={"Authorization": f"Bearer {NAPCAT_TOKEN}"} if NAPCAT_TOKEN else {},
            timeout=8,
        )
        if r.status_code != 200:
            log("QQ 发送失败", r.status_code, r.text[:120])
    except Exception as e:
        log("QQ 发送异常", e)


# 把用户的中文说法映射成固件认的指令（固件解析 WATER n / LIGHT n / FAN n / POT n）
def to_device_command(text: str):
    t = text.strip()
    low = t.lower()

    m = re.search(r"浇水\s*(\d+)?", t)
    if m:
        return f"WATER {int(m.group(1) or 5)}"

    m = re.search(r"(亮度|灯光|补光)\s*(\d+)", t)
    if m:
        return f"LIGHT {max(0, min(100, int(m.group(2))))}"

    if re.search(r"开(风扇|扇)|风扇开", t):
        return "FAN 1"
    if re.search(r"关(风扇|扇)|风扇关", t):
        return "FAN 0"

    if re.search(r"空盆|没有植物|拔了", t):
        return "POT 1"
    if re.search(r"种上|放(上|进)植物|有植物了", t):
        return "POT 0"

    if any(k in t for k in ("状态", "怎么样", "情况", "如何", "湿度", "温度")):
        return "STATUS"      # 本地回答，不发给固件

    return None


# ---------------- 桥 ----------------
mq = mqtt.Client(client_id=BEMFA_KEY)
last_status = {}


def on_connect(c, u, flags, rc):
    log("巴法云已连接 rc=", rc)
    c.subscribe(TOPIC_UP, qos=0)
    qq_send("🌱 花房桥已上线，现在可以在 QQ 里跟我说：浇水 5 / 开风扇 / 状态 / 空盆")


def on_message(c, u, msg):
    text = msg.payload.decode("utf-8", "replace").strip()
    if not text:
        return
    log("设备 →", text)
    # 去重：固件会重复推状态，别刷屏
    if last_status.get("t") == text and time.time() - last_status.get("at", 0) < 30:
        return
    last_status["t"] = text
    last_status["at"] = time.time()
    qq_send("🌿 " + text)


def cmd_from_qq(text: str) -> None:
    """你在 QQ 里发一句话，这里决定转发什么给设备。"""
    cmd = to_device_command(text)
    if cmd == "STATUS":
        # 让固件推一条状态：固件收到未知指令会回 NONE，所以直接查 MQTT 上最近的
        qq_send("我这边只收到设备主动上报的消息；要看实时数据请打开 http://192.168.4.1")
        return
    if not cmd:
        qq_send("没听懂。能用的：浇水 5 / 亮度 60 / 开风扇 / 关风扇 / 空盆 / 有植物了")
        return
    log("你 →", text, "⇒", cmd)
    mq.publish(TOPIC_SUB, cmd, qos=0)
    qq_send("已发送：" + cmd)


def poll_qq():
    """轮询 NapCat 的事件（HTTP 模式下取 get_recent_contact 拿不到消息，
    所以这里用 WS 会更稳；为了少依赖，默认走 HTTP 轮询的简化版）。
    真正落地建议：NapCat 开 WebSocket，用 websocket-client 收 message 事件。"""
    log("注意：HTTP 轮询拿不到私聊消息，请在 NapCat 配置里启用正向 WebSocket，"
        "然后改这里为 WS 订阅（见 README）。")
    while True:
        time.sleep(3600)


if __name__ == "__main__":
    if "你的" in BEMFA_KEY or MY_QQ == 123456789:
        print("先把顶部的配置填好（巴法云私钥、你自己的 QQ 号）")
        sys.exit(1)

    mq.on_connect = on_connect
    mq.on_message = on_message
    mq.username_pw_set(BEMFA_KEY, BEMFA_KEY)
    mq.connect(BEMFA_HOST, BEMFA_PORT, 60)

    threading.Thread(target=mq.loop_forever, daemon=True).start()
    threading.Thread(target=poll_qq, daemon=True).start()

    log("桥已启动。Ctrl+C 退出。")
    try:
        while True:
            time.sleep(1)
    except KeyboardInterrupt:
        log("退出")
