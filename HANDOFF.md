# HANDOFF —— 交接（写于上下文压缩前）

> 新会话从这里开始读。项目规则见 `CLAUDE.md`，接线见 `hardware/WIRING.md`，上电见 `hardware/BRINGUP.md`。

## 一、当前状态

**固件已烧录并跑通**（用户最后一次日志确认）：

```
cam: 传感器 PID=0x3660  320x240  自检 2578 字节 JPEG 头正常(FFD8)
plant: 热点已开启 SSID=SmartPlant 密码=smartplant → 192.168.4.1
plant: 读回盆状态：空盆
webserver: Web 管理界面已启动，端口 80（已开 CORS）
plant: P0 auto-water loop start, threshold=0 mV（0=未标定）
```

**前端**：`web/` 是唯一真源，独立部署在 `localhost:5173`（`web/serve.bat`）。

## 二、硬事实（别猜）

| 项 | 值 |
|---|---|
| 板子 | GOOUUU ESP32-S3-CAM V1.5（N16R8） |
| 工具链 | ESP-IDF v6.1，工程 `sample_project/` |
| 热点 | SSID `SmartPlant` / 密码 `smartplant` / **http://192.168.4.1** |
| 主 I2C | **I2C_NUM_0**，SDA=GPIO1，SCL=GPIO14 |
| 摄像头 SCCB | **I2C port 1**（esp32-camera 2.1.9 的默认），GPIO4/5 |
| PCA9685 | 0x40；`CH4`→PWM4→OUT4 **灯带**；`CH1`→PWM2→OUT2 **风扇**；`CH2`→PWM1→OUT1 空着 |
| 水泵 | GPIO47 → `PWM3` → `OUT3`（不走 PCA） |
| 其他 I2C | OLED 0x3C / SHT30 0x44 / ADS1115 0x48 |
| BH1750 | **报废**（LDO 坏，Vout 1~2V），待买 GY-302 |
| DeepSeek | `api.deepseek.com`，文本 `deepseek-chat`，**视觉 `deepseek-flash`**（见 §六） |

## 三、固件里已经做了什么（main.c ~1500 行）

- 传感器读取、OLED、PCA9685 灯/风扇、GPIO47 泵
- **昼夜节律呼吸灯**：日节律表 + ±3%/40s 呼吸，时钟由**手机网页 `settime` 灌入**（不用 NTP）
- **土壤标定**：网页记干/湿两点 → 算阈值存 NVS
- **自动浇水状态机** `WS_IDLE/WS_WATERING/WS_SOAKING`，四重护栏：未标定禁用 / 开机 60s 武装 / 连续 3 次确认 / 间隔 6h
- **空盆状态机**（新增）：`g_pot_empty` + NVS ns `"pot"`；`POT 0/1` 指令；`/api/state` 有 `pot_empty`；
  空盆时 **`WS_IDLE` 先 break、`ai_agent_task` 先 continue**（两处顺序已核）
- 浇水进度：`pump_left_s` / `pump_total_s`
- 手动浇水现在**会**更新 `last_water_ms`（之前是 bug）
- APSTA + 强制门户（DNS 劫持 + 404→302）、STA 重连退避 0/5s/30s、httpd keep-alive + CORS
- 组件：`bh1750` `cam`（`plant_cam_*` 前缀）`care_env`(30 项 test) `express`(19 项 test) `mqtt` `pca9685` `webserver`

### 固件待改（技术债）

1. **`execute_action` 的 WATER 分支是阻塞的**（`vTaskDelay` 5 秒），httpd 单任务 → 那 5 秒
   `/api/state` 全断。前端用"本地乐观动画"兜着（`localPumpUntil`）。**应改成开泵即返回，状态机到点关泵。**
2. 没有 `species` / `health` / `vision_ts` 字段（视觉做完了再加）。

## 四、前端做了什么（`web/index.html`，约 1900 行，79KB）

**布局**：整屏 3D canvas + 三列 grid（`260px 1fr 260px`）白卡浮层。
- 左列：温度/湿度/土壤/光照 四张数据卡 + 「品种」（3 品种 × 3 阶段）+ 「季节」「天气」按钮
- 右列：**AI 管家卡**（脉冲点 + 最近一条 AI 事件）、**盆里有植物**开关、补光灯、风扇、
  浇水（秒数+按钮+进度条）、土壤标定、交互记录、摄像头
- 中间留空给模型，`pointer-events:none` 让拖拽直达 OrbitControls

**3D（three.js r160，vendored 在 `web/vendor/three/`）**：

| 对象 | 说明 |
|---|---|
| 植物舱 | 平台 + 舱底环 + 4 立柱 + 顶盖 + 顶盖灯环 + 玻璃罩（`opacity .055`, `depthWrite:false`） |
| **罩子自适应** | `syncPod(plantH)`：净高 = `plantH + 0.34`，换品种/阶段自动重建（`buildPlant` 末尾调 `announceHeight`） |
| 花盆 | `LatheGeometry(pts, 24)` + 托盘；盆色随品种 |
| 植物 | **数据驱动**：`SPECIES{succulent/mint/tomato}` × `stageScale(0/.58,1/1.0,2/1.12)`；三种叶形 `round/ovate/lobed`；番茄开花挂果 |
| 风扇 | 三圈护网 + 辐条 + 3 叶，**在舱内** `(0.52, 0.09, -0.50)` |
| 水 | 10 滴 + 土面涟漪；`pumping = target.pump \|\| Date.now() < burstUntil` |
| AI 状态 | **没有 3D 小球了**（用户看不懂），只在卡片里 |
| 四季 | `SEASON{spring/summer/autumn/winter}` → 叶色（与品种色 lerp .55）+ 天空 + 地面色 |
| 天气 | `sun/cloud/rain/snow`；雨 = 220 条 LineSegments；云 3 团；太阳 1 个 |
| 背景 | **无墙无窗**（用户嫌丑），只有地板上的**矮木几 + 2 盆陪衬植物** |
| 粒子 | **已全删**（用户嫌没用） |

**真实天气**：Open-Meteo（免费无 key），浏览器侧 fetch，20min 刷新。
坐标 `WX_LAT=36.65, WX_LON=117.12`（济南），`WX_CITY='济南'`。失败则显示「天气：手动」。

**界面约定**：实心白卡 `#FFFFFF` + 描边 `#E2EFE7` + 圆角 22/13/pill，主绿 `#15803D`
（取自 ui-ux-pro-max 的 Organic Biophilic）。**不要深色**。系统字体，无外部依赖。

## 五、工具与踩过的坑（重要）

### 起服务器（必须，别用 `python -m http.server`）

```powershell
双击 web\serve.bat        # 或 python web/serve.py 5173（或 node web/serve.js 5173）
```

**为什么必须用这几个脚本**：Windows 注册表把 `.js` 记成 `text/plain`，`python -m http.server`
会照发，浏览器**拒绝执行 ES module**（3D 一片空白）。`serve.py`/`serve.js` 把 MIME 钉成
`text/javascript`。`serve.bat` 必须是 **纯 ASCII + CRLF**（中文/LF 会让 cmd 解析崩）。

### 我踩过、你必须知道的坑

| 坑 | 表现 | 对策 |
|---|---|---|
| PowerShell `Get-Content -Raw` + `Set-Content` | 中文全变乱码（PS 5.1 按 GBK 读） | 用 `edit` 工具或 Python/node 读写 |
| PowerShell 里内联 `node -e "..."` | `&`、`"`、`[]` 被 PS 解析坏 | 写成 `.js`/`.py` 文件再跑 |
| 用 `node --check` 当验证 | 只能查语法，**TDZ / undefined 全漏** | 用 §七 的执行桩 |
| `Select-String` 撞到 `.map` | 输出几 MB 二进制刷屏 | 限定 `-Include *.c,*.h,*.md` |
| 沙箱起 Chromium | `FATAL mojo platform_channel` | **无法截图**，只能算坐标 + 静态验证 |
| 子进程写 `sample_project/` | 沙箱 ACL 拒绝 | 编译/烧录只能用户手动做 |

## 六、下一步（用户已确认方向）

### 1. AI 视觉（下一步就做这个）

[DeepSeek Vision 文档](https://api-docs.deepseek.com/guides/vision/)：模型 **`deepseek-flash`**，
OpenAI 兼容，图片用 `data:image/jpeg;base64,...`；**单图 ≤1024 tokens**（缩到约 1300×1300 等效），
body ≤48MiB。我们的 JPEG 只有 3~8KB，**固件自己就能调**（和现有 `deepseek_chat` 同一条路）。

**推荐两步走**：
1. **PC 侧先验证**：`tools/vision/see.py` —— 从 `192.168.4.1/api/snapshot` 取图 → 调 `deepseek-flash`
   → 结果写 `web/vision.json` → 网页 AI 卡读它显示。**零固件改动，PC 有网就能试。**
   需要：用户的 DeepSeek key（在 `sample_project/main/secrets.h`）+ 电脑能上外网。
2. **再搬进固件**：拍照 → base64 → POST；`/api/state` 加 `species` / `health` / `vision_ts`，
   前端 `update(s)` 里已有 `if (s.species)` 钩子会自动切品种。

### 2. 双向消息（QQ）

`tools/qq_bridge/bridge.py` + `README.md` 已写：
固件 `esp32smartplant`（订阅）/ `esp32smartplant/up`（发布）↔ 桥 ↔ NapCat OneBot ↔ QQ。
**发消息已实现，收消息是 TODO**（OneBot HTTP 只能发，收必须 WebSocket，README 第四节有要贴的代码）。
阻塞：一个小号 QQ + 电脑常开 + 外网。

### 3. 其它待办（按优先级）

| # | 事 | 说明 |
|---|---|---|
| 1 | 固件 WATER 非阻塞 | 见 §三 技术债 1 |
| 2 | SS34 续流二极管 | 泵在裸跑，拿 MOS 雪崩硬扛（¥2） |
| 3 | BH1750 换 GY-302 | 光照无数据 |
| 4 | 删固件里旧 `components/webserver/index.html` | 省 37KB，消除两份漂移 |
| 5 | 浮球开关 / 加热膜 | 防干烧 / 冬天 |
| 6 | **`.glb` 真模型** | 用户嫌程序化几何丑。用户下一个 CC 协议 `.glb` 丢 `web/assets/`，用 `GLTFLoader` 接（`serve.js` 已支持 `model/gltf-binary` 的 MIME） |
| 7 | **封闭舱 + 导轨喷淋（v2 概念）** | 构想/尺寸/采购/风险全在 `hardware/POD_V2.md`；可拖动模型 `web/pod.html`（参数 `web/pod_concept.mjs`）；概念图 `hardware/concept/`；Blender 用 `web/assets/pod_concept.obj`。**还没动固件** |

## 七、验证方法（必须做，别再只查语法）

把 `index.html` 里的 `<script type="module">` 抽出来，用 **THREE 桩**在 Node 里真跑一遍：

```
桩要点：
- base() 返回带 position/rotation/scale/material/color/emissive/attributes 的对象
  （材质对象本身也要有 color/emissive，几何对象本身也要有 attributes）
- Proxy 兜住任意 THREE.X 构造器；BufferAttribute 必须拿到真实 typed array
- document.getElementById 返回假 el（clientWidth/textContent/classList/...）
- requestAnimationFrame 只跑 N 帧
- 然后遍历调用 window.twin3d 的 setSpecies/setSeason/setWeather/pumpBurst/update
```

**这套桩抓出过 TDZ 和 `steelDark is not defined` 两个致命 bug（页面全白）。**

## 八、用户的硬性偏好（踩过很多次）

- **不要深色**：植物主题别做黑漆漆仪表盘（浅色纸感 + 叶绿 + 陶土）
- **不要没用的装饰**：粒子已删、背景墙已删、AI 小球已删。**东西越少越好**
- **不要"看起来对但一跑就炸"**：他吃过大亏（serve.bat 乱码、MIME 错、TDZ 白屏）
- **按钮语义要明确**：状态和动作别混，`打开/关闭` 改成 switch
- **方案定了别反复改**，改前说清改哪、为什么、影响什么
- 主题：**科技 + 植物并存**（智能植物舱），但保持浅色
- 名字：**花房**（`SmartPlant` 作副标题）
