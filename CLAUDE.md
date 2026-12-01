# SmartPlant Hub — 工程规则

> 面向本项目（ESP-IDF v6.1 / C / FreeRTOS）的编码与架构规则。
> 项目上下文见 `ROADMAP.md`（硬件/引脚/路线）与 `DESIGN_AGENT.md`（统一 AI Agent 架构）。

## 1. 架构：深模块与单一 owner

- **深模块优先**：接口要远简单于实现。避免"浅模块"（接口复杂度 ≈ 实现复杂度）。
- **删除测试（deletion test）**：考虑删掉某个模块/函数——若删除后复杂度"集中到一处"，说明它是真正的抽象；若只是"换个地方"，说明它是浅模块，不值得单独存在。
- **locality**：相关逻辑放一起。别为了"可测"硬抽纯函数——真正的 bug 常在"怎么被调用"上，不在函数本身。
- **一个执行器只有一个 owner**：泵、灯等硬件只能被一个模块/任务驱动。禁止多处直接操作同一 GPIO。

## 2. 测试：在"接缝"处测，不测内部

- **接缝（seam）= 公开接口**：C 固件的 seam 是模块头文件（`.h`）里的函数、HAL 层、以及系统边界。
- **只 mock 系统边界**：I2C/ADC 硬件、WiFi/HTTP、MQTT、DeepSeek、微信 webhook、时间/随机。**不 mock 自己的模块**——传感器解析、标定、决策/状态机逻辑直接测真实实现。
- **依赖注入以可测**：外部依赖用参数/句柄传入（如 `i2c_master_bus_handle_t`、函数指针），别硬编码全局。
- **Red → Green → Refactor**：先写失败测试，再写最小实现。
- **三个反模式要避开**：
  - **tautological**：期望值用和实现同样的算法重算，测试永远通过、永远抓不到错。
  - **implementation-coupled**：测 static 函数/内部状态，重构就碎。
  - **horizontal-slicing**：一次写一堆测试再写实现；应一条测试 → 一条实现 → 重复（垂直切片）。
- **host test 优先**：纯逻辑（标定换算、协议解析、状态机转移）用 ESP-IDF 的 host test 惯例（Unity + `test/host/`，参考已引入的 `components/mqtt/test/host`）在 PC 上跑；只有碰硬件的才留到 target。

## 3. 固件通用

- ISR 最小化，工作交给任务/队列/事件组/定时器。
- 检查并传播 `esp_err_t`；失败路径打可定位的日志。
- 并发、ISR 安全、内存生命周期、看门狗是**第一等关注点**，不是事后补。

## 4. 前后端分离（2026-11 起）

- **前端不在固件里**。真源是仓库根目录的 `web/`（独立部署，`file://` 双击或本地服务器都能跑）。
- 固件只提供 `GET /api/state`、`/api/snapshot`、`/api/ai`、`/api/action`，并**必须带 CORS 头**
  （`Access-Control-Allow-Origin: *`），否则浏览器跨域读不到。
- `components/webserver/index.html` 只是历史遗留的兜底页；**别再往里加功能**，确认新前端稳定后删掉。
- 想改样式/加动画/上 3D → 改 `web/`，保存刷新即可，不要为这个重新烧固件。
- 前端里所有接口地址必须走 `API` 常量（支持 `?api=http://ip` 覆盖），不许硬编码 `192.168.4.1`。
