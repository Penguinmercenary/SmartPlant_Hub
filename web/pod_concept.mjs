/*
 * pod_concept.mjs —— 智能植物仓 v2「柜式 · 导轨喷淋」的参数化概念模型（单一真源）
 *
 * 形态参照市售柜式育苗箱：铝型材 2020 框架 + 亚克力板 + 双开前门 + 顶部灯条
 * + 侧壁循环风扇 + 顶部控制器 + 外挂水箱。3×2 六个盆位。
 *
 * 单位：毫米（mm）。坐标系：Y 向上，原点 = 底座底面中心。
 *   X = 左右（导轨行程方向），Z = 前后（+Z 是正面 / 双开门），Y = 高
 *
 * 两份消费者共用这一份数据：
 *   web/pod.html        → three.js 实时预览（可拖动、可演示）
 *   tools/pod_obj.mjs   → 导出 web/assets/pod_concept.obj 给 Blender 细化
 *
 * 改尺寸只改这里，别在两个地方各写一遍。
 */

export const PRODUCT = {
  name: '花房 v2 · 柜式导轨喷淋',
  envelope_mm: [560, 380, 460],   // 柜体宽 × 深 × 高（外挂水箱再往右 60）
  volume_l: 63.0,                 // 柜内净空约 63 L
  target_rh: [58, 68],            // 加湿下界 58% + 迟滞 10%（care_env 默认值）
  target_c: [18, 28],
  pots: { cols: 3, rows: 2, dia_mm: 90 },
};

export const MATERIALS = {
  bodyW:      { color: 0xF2EFE9, metalness: 0.00, roughness: 0.74 },
  bodyT:      { color: 0xE4DFD4, metalness: 0.00, roughness: 0.84 },
  alu:        { color: 0xB9C2CB, metalness: 0.90, roughness: 0.24 },
  aluDark:    { color: 0x8B959F, metalness: 0.90, roughness: 0.32 },
  steel:      { color: 0x7E8A96, metalness: 0.94, roughness: 0.18 },
  dark:       { color: 0x2B3038, metalness: 0.35, roughness: 0.45 },
  glass:      { color: 0xEAF9FF, metalness: 0.00, roughness: 0.02, opacity: 0.06, clearcoat: 1 },
  bottle:     { color: 0xD8F2FF, metalness: 0.00, roughness: 0.05, opacity: 0.26, clearcoat: 1 },
  bodyT2:     { color: 0xDCD6C9, metalness: 0.00, roughness: 0.88 },
  water:      { color: 0x59C3E6, metalness: 0.00, roughness: 0.08, opacity: 0.40 },
  terracotta: { color: 0xC9765A, metalness: 0.00, roughness: 0.86 },
  soil:       { color: 0x4A3728, metalness: 0.00, roughness: 0.96 },
  leaf:       { color: 0x3F8F4F, metalness: 0.00, roughness: 0.68 },
  stem:       { color: 0x4E7A3E, metalness: 0.00, roughness: 0.72 },
  lamp:       { color: 0xFFF8E8, metalness: 0.00, roughness: 0.50, emissive: 0xF6D79A, emissiveIntensity: 0.75 },
  screen:     { color: 0x1B2229, metalness: 0.20, roughness: 0.25, emissive: 0x7FD6F5, emissiveIntensity: 0.45 },
  mist:       { color: 0xB7DCFF, metalness: 0.00, roughness: 0.30, opacity: 0.16, emissive: 0xCFE8FF, emissiveIntensity: 0.25 },
  hose:       { color: 0xA2AEBA, metalness: 0.10, roughness: 0.55 },
  accent:     { color: 0x15803D, metalness: 0.10, roughness: 0.45 },
};

/* ================= 柜体（框架 + 板 + 门 + 顶部） ================= */
const SHELL = [
  /* 底座 */
  { id: 'plinth', t: 'box', s: [540, 40, 360], p: [0, 20, 0], mat: 'bodyW' },
  { id: 'foot_lf', t: 'cyl', r1: 16, r2: 16, h: 14, p: [-240, 7, 150], mat: 'dark' },
  { id: 'foot_rf', t: 'cyl', r1: 16, r2: 16, h: 14, p: [240, 7, 150], mat: 'dark' },
  { id: 'foot_lb', t: 'cyl', r1: 16, r2: 16, h: 14, p: [-240, 7, -150], mat: 'dark' },
  { id: 'foot_rb', t: 'cyl', r1: 16, r2: 16, h: 14, p: [240, 7, -150], mat: 'dark' },

  /* 铝型材 2020 立柱（40..440） */
  { id: 'post_lf', t: 'box', s: [20, 400, 20], p: [-270, 240, 170], mat: 'alu' },
  { id: 'post_rf', t: 'box', s: [20, 400, 20], p: [270, 240, 170], mat: 'alu' },
  { id: 'post_lb', t: 'box', s: [20, 400, 20], p: [-270, 240, -170], mat: 'alu' },
  { id: 'post_rb', t: 'box', s: [20, 400, 20], p: [270, 240, -170], mat: 'alu' },

  /* 顶部横梁 */
  { id: 'rail_top_f', t: 'box', s: [540, 20, 20], p: [0, 430, 170], mat: 'alu' },
  { id: 'rail_top_b', t: 'box', s: [540, 20, 20], p: [0, 430, -170], mat: 'alu' },
  { id: 'rail_top_l', t: 'box', s: [20, 20, 340], p: [-270, 430, 0], mat: 'alu' },
  { id: 'rail_top_r', t: 'box', s: [20, 20, 340], p: [270, 430, 0], mat: 'alu' },
  /* 底部横梁 */
  { id: 'rail_bot_f', t: 'box', s: [540, 20, 20], p: [0, 50, 170], mat: 'alu' },
  { id: 'rail_bot_b', t: 'box', s: [540, 20, 20], p: [0, 50, -170], mat: 'alu' },
  { id: 'rail_bot_l', t: 'box', s: [20, 20, 340], p: [-270, 50, 0], mat: 'alu' },
  { id: 'rail_bot_r', t: 'box', s: [20, 20, 340], p: [270, 50, 0], mat: 'alu' },

  /* 亚克力板：左 / 右 / 背 / 顶（前脸是门） */
  { id: 'panel_l', t: 'box', s: [4, 360, 320], p: [-278, 240, 0], mat: 'glass' },
  { id: 'panel_r', t: 'box', s: [4, 360, 320], p: [278, 240, 0], mat: 'glass' },
  { id: 'panel_b', t: 'box', s: [556, 360, 4], p: [0, 240, -178], mat: 'glass' },
  { id: 'panel_top', t: 'box', s: [556, 4, 376], p: [0, 442, 0], mat: 'glass' },
  { id: 'floor', t: 'box', s: [556, 14, 376], p: [0, 47, 0], mat: 'bodyT' },

  /* 双开前门（60..380，各 264 宽）——亚克力几乎透明，靠边框才看得出是"门" */
  { id: 'door_l', t: 'box', s: [264, 320, 6], p: [-136, 220, 179], mat: 'glass' },
  { id: 'door_r', t: 'box', s: [264, 320, 6], p: [136, 220, 179], mat: 'glass' },
  { id: 'door_l_top', t: 'box', s: [268, 10, 12], p: [-136, 375, 179], mat: 'aluDark' },
  { id: 'door_l_bot', t: 'box', s: [268, 10, 12], p: [-136, 65, 179], mat: 'aluDark' },
  { id: 'door_l_out', t: 'box', s: [10, 320, 12], p: [-268, 220, 179], mat: 'aluDark' },
  { id: 'door_l_in',  t: 'box', s: [10, 320, 12], p: [-6, 220, 179], mat: 'aluDark' },
  { id: 'door_r_top', t: 'box', s: [268, 10, 12], p: [136, 375, 179], mat: 'aluDark' },
  { id: 'door_r_bot', t: 'box', s: [268, 10, 12], p: [136, 65, 179], mat: 'aluDark' },
  { id: 'door_r_out', t: 'box', s: [10, 320, 12], p: [268, 220, 179], mat: 'aluDark' },
  { id: 'door_r_in',  t: 'box', s: [10, 320, 12], p: [6, 220, 179], mat: 'aluDark' },
  { id: 'handle_l', t: 'box', s: [9, 54, 9], p: [-16, 226, 185], mat: 'steel' },
  { id: 'handle_r', t: 'box', s: [9, 54, 9], p: [16, 226, 185], mat: 'steel' },

  /* 门楣（放控制器） */
  { id: 'header', t: 'box', s: [556, 40, 12], p: [0, 400, 179], mat: 'bodyW' },
  { id: 'header_accent', t: 'box', s: [556, 4, 3], p: [0, 383, 184], mat: 'accent' },
  { id: 'ctrl_box', t: 'box', s: [176, 30, 8], p: [110, 400, 186], mat: 'dark' },
  { id: 'ctrl_screen', t: 'box', s: [84, 18, 2], p: [86, 400, 191], mat: 'screen' },
  { id: 'ctrl_btn1', t: 'cyl', r1: 5, r2: 5, h: 4, axis: 'z', p: [160, 406, 191], mat: 'aluDark' },
  { id: 'ctrl_btn2', t: 'cyl', r1: 5, r2: 5, h: 4, axis: 'z', p: [160, 394, 191], mat: 'aluDark' },
  { id: 'logo', t: 'box', s: [70, 18, 2], p: [-180, 400, 186], mat: 'accent' },

  /* 通风：背板上两条可调进气缝 + 半掩滑片 */
  { id: 'vent_l', t: 'box', s: [90, 12, 3], p: [-140, 300, -176], mat: 'dark' },
  { id: 'vent_r', t: 'box', s: [90, 12, 3], p: [140, 300, -176], mat: 'dark' },
  { id: 'vent_slide_l', t: 'box', s: [58, 20, 3], p: [-156, 300, -173], mat: 'bodyW' },
  { id: 'vent_slide_r', t: 'box', s: [58, 20, 3], p: [156, 300, -173], mat: 'bodyW' },

  /* 内部：搁板 + 抽拉接水盘 */
  { id: 'shelf', t: 'box', s: [520, 8, 320], p: [0, 104, 0], mat: 'bodyW' },
  { id: 'tray', t: 'box', s: [510, 16, 310], p: [0, 80, 0], mat: 'dark' },
  { id: 'tray_pull', t: 'box', s: [40, 22, 8], p: [0, 80, 184], mat: 'aluDark' },

  /* 顶部灯条 ×2 */
  { id: 'led_bar_a', t: 'box', s: [470, 10, 26], p: [0, 392, 95], mat: 'lamp' },
  { id: 'led_bar_b', t: 'box', s: [470, 10, 26], p: [0, 392, -95], mat: 'lamp' },

  /* 侧壁循环风扇（只搅动空气，不排气） */
  { id: 'circ_l_ring', t: 'torus', R: 30, r: 3, p: [-274, 250, 0], mat: 'aluDark' },
  { id: 'circ_l_hub', t: 'cyl', r1: 7, r2: 7, h: 12, axis: 'x', p: [-272, 250, 0], mat: 'dark' },
  { id: 'circ_l_b1', t: 'box', s: [1.6, 44, 10], p: [-273, 250, 0], mat: 'bodyT' },
  { id: 'circ_l_b2', t: 'box', s: [1.6, 44, 10], p: [-273, 250, 0], r: [120, 0, 0], mat: 'bodyT' },
  { id: 'circ_r_ring', t: 'torus', R: 30, r: 3, p: [274, 250, 0], mat: 'aluDark' },
  { id: 'circ_r_hub', t: 'cyl', r1: 7, r2: 7, h: 12, axis: 'x', p: [272, 250, 0], mat: 'dark' },
  { id: 'circ_r_b1', t: 'box', s: [1.6, 44, 10], p: [273, 250, 0], mat: 'bodyT' },
  { id: 'circ_r_b2', t: 'box', s: [1.6, 44, 10], p: [273, 250, 0], r: [120, 0, 0], mat: 'bodyT' },

  /* 顶部排气风扇（通风口，向外抽） */
  { id: 'exh_hole', t: 'cyl', r1: 34, r2: 34, h: 5, p: [0, 444, -120], mat: 'dark' },
  { id: 'exh_ring', t: 'torus', R: 36, r: 2, p: [0, 445, -120], mat: 'alu' },
  { id: 'exh_hub', t: 'cyl', r1: 8, r2: 8, h: 12, p: [0, 448, -120], mat: 'dark' },
  { id: 'exh_b1', t: 'box', s: [56, 2, 12], p: [0, 448, -120], mat: 'bodyT' },
  { id: 'exh_b2', t: 'box', s: [56, 2, 12], p: [0, 448, -120], r: [0, 120, 0], mat: 'bodyT' },
  { id: 'exh_b3', t: 'box', s: [56, 2, 12], p: [0, 448, -120], r: [0, 240, 0], mat: 'bodyT' },

  /* 外挂水箱（右侧，可拧下来加水） */
  { id: 'bottle', t: 'cyl', r1: 38, r2: 38, h: 170, p: [305, 125, 0], mat: 'bottle' },
  { id: 'bottle_water', t: 'cyl', r1: 34, r2: 34, h: 100, p: [305, 100, 0], mat: 'water' },
  { id: 'bottle_cap', t: 'cyl', r1: 22, r2: 22, h: 26, p: [305, 222, 0], mat: 'dark' },
  { id: 'bottle_bracket', t: 'box', s: [30, 10, 70], p: [283, 110, 0], mat: 'aluDark' },

  /* 导轨（X 轴，行程 ±165）+ 滑块 + 喷头 */
  { id: 'rail_br_l', t: 'box', s: [18, 24, 74], p: [-236, 360, 0], mat: 'dark' },
  { id: 'rail_br_r', t: 'box', s: [18, 24, 74], p: [236, 360, 0], mat: 'dark' },
  { id: 'rod_f', t: 'cyl', r1: 5, r2: 5, h: 470, axis: 'x', p: [0, 360, 32], mat: 'steel' },
  { id: 'rod_b', t: 'cyl', r1: 5, r2: 5, h: 470, axis: 'x', p: [0, 360, -32], mat: 'steel' },
  { id: 'carriage', t: 'box', s: [42, 26, 68], p: [0, 360, 0], mat: 'dark' },
  { id: 'carriage_band', t: 'box', s: [44, 4, 70], p: [0, 349, 0], mat: 'accent' },
  { id: 'nozzle_stem', t: 'cyl', r1: 3.6, r2: 3.6, h: 22, p: [0, 336, 0], mat: 'steel' },
  { id: 'nozzle_head', t: 'cyl', r1: 8, r2: 3, h: 16, p: [0, 317, 0], mat: 'dark' },
  { id: 'mist_cone', t: 'cyl', r1: 3, r2: 72, h: 100, p: [0, 259, 0], mat: 'mist' },

  /* 水管：水箱 → 顶部 → 滑块 */
  { id: 'hose', t: 'tube', r: 3, path: [
      [305, 210, 0], [300, 330, 40], [240, 400, 60], [120, 394, 30], [20, 368, 8], [0, 360, 2],
  ], mat: 'hose' },

  /* 腔内两点测湿（SHT30 ×2，将来走 TCA9548A 多路器） */
  { id: 'sht30_l', t: 'box', s: [16, 12, 8], p: [-212, 220, -150], mat: 'bodyW' },
  { id: 'sht30_l_louver', t: 'box', s: [19, 15, 3], p: [-212, 220, -145], mat: 'dark' },
  { id: 'sht30_r', t: 'box', s: [16, 12, 8], p: [212, 220, -150], mat: 'bodyW' },
  { id: 'sht30_r_louver', t: 'box', s: [19, 15, 3], p: [212, 220, -145], mat: 'dark' },
];

/* ================= 盆 + 植物（3 × 2） ================= */
const POT_PROFILE = [
  [0, 0], [34, 0], [37, 4], [42, 70], [45, 76], [46, 78],
  [42, 78], [39, 72], [35, 68], [0, 68],
];

const POT_SITES = [
  { x: -165, z: -62 }, { x: 0, z: -62 }, { x: 165, z: -62 },
  { x: -165, z: 86 }, { x: 0, z: 86 }, { x: 165, z: 86 },
];

const POTS = [];
POT_SITES.forEach((s, i) => {
  const leafTilt = [0, 24, -18][i % 3];
  POTS.push(
    { id: `pot_${i}`,  t: 'lathe', p: [s.x, 108, s.z], mat: 'terracotta', prof: POT_PROFILE },
    { id: `soil_${i}`, t: 'cyl', r1: 39, r2: 39, h: 6, p: [s.x, 182, s.z], mat: 'soil' },
    { id: `stem_${i}`, t: 'cyl', r1: 2.4, r2: 1.8, h: 74, p: [s.x, 219, s.z], mat: 'stem' },
    { id: `lf_${i}_a`, t: 'sphere', r: 1, s: [34, 7, 16], p: [s.x + 23, 248, s.z + 6],
      r: [0, -18, -14 + leafTilt * 0.3], mat: 'leaf' },
    { id: `lf_${i}_b`, t: 'sphere', r: 1, s: [33, 7, 15], p: [s.x - 24, 240, s.z - 7],
      r: [0, 158, -10 + leafTilt * 0.3], mat: 'leaf' },
    { id: `lf_${i}_c`, t: 'sphere', r: 1, s: [30, 6, 14], p: [s.x + 4, 262, s.z - 19],
      r: [0, -70, -8], mat: 'leaf' },
    { id: `lf_${i}_d`, t: 'sphere', r: 1, s: [29, 6, 14], p: [s.x - 5, 268, s.z + 15],
      r: [0, 100, -6], mat: 'leaf' },
    { id: `lf_${i}_e`, t: 'sphere', r: 1, s: [26, 6, 12], p: [s.x + 2, 276, s.z - 2],
      r: [0, 20, -4], mat: 'leaf' },
  );
});

export const PARTS = [...SHELL, ...POTS];

/* 概念图 / 讲解用的标注（位置跟着上面的零件走） */
export const LABELS = [
  { text: '排气风扇（顶部向外抽）', pos: [0, 450, -120], side: 'left' },
  { text: '灯条 ×2', pos: [-150, 392, 95], side: 'left' },
  { text: '导轨 + 滑块', pos: [236, 360, 32], side: 'right' },
  { text: '移动喷头', pos: [0, 317, 0], side: 'left' },
  { text: '侧壁循环风扇', pos: [274, 250, 0], side: 'right' },
  { text: '可调进气缝（背板）', pos: [140, 300, -176], side: 'right' },
  { text: '双开前门 + 磁吸', pos: [-136, 160, 184], side: 'left' },
  { text: '控制器（温湿度 + 按钮）', pos: [110, 400, 190], side: 'right' },
  { text: '外挂水箱 1.2L', pos: [305, 150, 0], side: 'right' },
  { text: '搁板 + 抽拉接水盘', pos: [0, 90, 170], side: 'left' },
  { text: '6 盆位（Ø90）', pos: [165, 150, 86], side: 'right' },
];

/* 视角预设：name → 相机位置 / 看向点 / fov （mm）
 * 柜体 560×380×460（含水箱约 620 宽），距离按"物件高度 ≈ 画面高 60%"算。 */
export const VIEWS = {
  hero:  { cam: [760, 470, 1000], target: [0, 230, 0], fov: 30 },
  rail:  { cam: [300, 470, 470],  target: [0, 350, 0], fov: 34 },
  front: { cam: [0, 250, 2150],   target: [0, 235, 0], fov: 20 },
  top:   { cam: [60, 1500, 190],  target: [0, 380, 0], fov: 28 },
};
