# -*- coding: utf-8 -*-
"""
已作废 —— 本文件原先生成 v3 的「四域 + MB102」拓扑图，那套方案已经废弃
（MB102 被 2.9A 负载打坏；3V3 与 5V 已改为从 ESP32 取 + 一个充电头）。

保留这个文件名只作**跳板**：运行它 = 运行现行的 `wiring_gen.py`
（两个电源域 + 四路 MOS + 一根端子一根线）。

现行接线图：`wiring.png`　说明：`WIRING.md`　步骤：`BRINGUP.md`
"""
import os
import runpy

here = os.path.dirname(os.path.abspath(__file__))
runpy.run_path(os.path.join(here, "wiring_gen.py"), run_name="__main__")
