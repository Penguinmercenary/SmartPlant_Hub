# web —— 花房前端（独立部署）

这个目录是**独立的前端工程**，不再编进 ESP32 固件。
ESP32 只做一件事：提供状态数据（`/api/state`、`/api/snapshot`、`/api/ai`）。
网页端的建模、动画、3D，全部在这里做。

## 为什么拆开

| | 编进固件（旧） | 独立前端（新） |
|---|---|---|
| 改样式 | 要 `idf.py build` + 烧录 | 保存 + 刷新浏览器 |
| 体积 | 占 flash，走 2.4G AP 传 | 本地/服务器，随便多大 |
| 3D 建模 | 不可能（three.js 约 600KB） | 直接上 three.js / R3F |
| ESP32 的活 | 采集 + 网页 + 渲染 | **只发数据** |

## 怎么跑

设备先开热点（SSID `SmartPlant` / 密码 `smartplant`），电脑连上。

### 方式一：双击打开（只有数据 + 控制，没有 3D）

**直接双击 `web/index.html`**，用 Chrome/Edge 打开。

设备已开 `Access-Control-Allow-Origin: *`，而 `file://` 的 Origin 是 `null`，`*` 能匹配，
所以数据照样拉得到，不用记端口也不用守着一个终端窗口。

> 改了代码看不到变化时按 **Ctrl+F5** 强刷（`file://` 缓存比较顽固）。
>
> ⚠️ 3D 孪生用 ES module + importmap，浏览器在 `file://` 下会拦本地模块，
> 所以双击打开时 3D 不显示（卡片里会提示）。看 3D 用下面的「方式二」。

### 方式二：本地服务器（完整功能，含 3D 孪生）

**双击 `web/serve.bat`**（会自动开浏览器并起服务），或者手动：

```powershell
cd D:\MCU\ESP32_code\SmartPlant_Hub\web
python -m http.server 5173
```

浏览器开 <http://localhost:5173>。

> 服务器要一直开着；关掉窗口就会出现 `ERR_CONNECTION_REFUSED`。
>
> 想要热更新/打包再上 Vite，当前这一步不需要。

## 接口地址

默认指向 `http://192.168.4.1`（设备热点固定地址）。三种改法：

```
http://localhost:5173/                       → 用默认 192.168.4.1
http://localhost:5173/?api=http://192.168.1.50  → 临时换（会记进 localStorage）
localStorage.removeItem('sp_api')             → 控制台里执行，恢复默认
```

设备已开 CORS（`Access-Control-Allow-Origin: *`），所以跨域 GET 能读。
图片用 `<img src="http://192.168.4.1/api/snapshot">`，跨域图片不需要 CORS。

## 接口一览

| 接口 | 说明 |
|---|---|
| `GET /api/state` | 一坨 JSON：温湿度、土壤、光照、灯/风扇/泵、表情、浇水进度、昼夜、外网状态 |
| `GET /api/action?action=X&value=N` | `water`(秒) / `light`(0-100) / `fan`(0/1) / `auto`(0/1) / `settime`(epoch) / `cal_dry` / `cal_wet` / `cal_clear` |
| `GET /api/snapshot` | 一帧 JPEG（320×240），摄像头不可用时 503 |
| `GET /api/ai` | 最近 8 条 AI/动作事件（交互记录） |

## 下一步可以做（只有独立前端才做得到）

1. **精模 3D**：现在 3D 是程序化搭的（基本体拼的花盆/植株 + 表情 + 浇水/灯光动画）；下一步换成 .glb 花盆模型（Blender 导出，可装 `blender-to-web-export` skill），表情用 morph target 或贴图切换
2. **生长历程**：把每天的 `/api/snapshot` 存下来做时间轴对比（老师说的"生长状况"）
3. **换掉轮询**：改成 SSE/WebSocket，注意 `/api/*` 的 socket 池只有 6 个

## 注意

- 这份 `index.html` 和 `sample_project/components/webserver/index.html`（固件里的兜底版）**目前是两份**。
  改动请以**这里为准**，等确认好用后，我会把固件里那份删掉，省 37KB flash 并彻底消除漂移。
- 别用 PowerShell 的 `Get-Content -Raw` + `Set-Content` 处理这个文件（PS 5.1 会按 GBK 读、
  写回去中文全变乱码）。用编辑器或 node 读写。
