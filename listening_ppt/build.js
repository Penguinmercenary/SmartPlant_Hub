const pptxgen = require('pptxgenjs');

const pres = new pptxgen();
pres.layout = 'LAYOUT_WIDE'; // 13.33 x 7.5
pres.author = 'SmartPlant Hub';
pres.title = 'CET-4 Listening — News Report 1 (Q1–Q2)';

// ---- 配色（无 #，6 位 hex）----
const C = {
  navy: '1E3A5F',
  ink: '24292F',
  muted: '6B7280',
  card: 'F2F6FA',
  amber: 'F5B301',
  highlight: 'FFF3B0',
  white: 'FFFFFF',
  line: 'D6DEE8',
  tag: 'B45309',
};

const FONT = 'Calibri';
const FONT_CN = 'Microsoft YaHei';

const ML = 0.6;            // 左右边距
const CW = 13.33 - ML * 2; // 内容宽 12.13

const AUDIO = 'D:/MCU/ESP32_code/SmartPlant_Hub/listening_ppt/q1q2.mp3';
const OUT = 'C:/Users/LSY/Desktop/英语听力ppt/英语听力Q1-Q2.pptx';

// ================= 数据 =================
const vocab = [
  ['be charged with', '被指控（≈ accused of）'],
  ['allegedly', '据称；涉嫌'],
  ['violate a city law', '违反市法规'],
  ['feed wild animals', '投喂野生动物'],
  ['rat problem', '鼠患'],
  ['be prohibited to do', '被禁止做…'],
  ['intention', '意图；本意'],
  ['benefit (v.)', '受益；获益'],
  ['get … under control', '把…控制住'],
  ['blame sb. for sth.', '因…责备某人'],
  ['administration director', '市政管理部门主任'],
  ['newly installed cameras', '新安装的摄像头'],
];

const questions = [
  {
    label: 'Question 1',
    text: 'What do we learn from the report about the 55-year-old woman?',
    options: [
      'She was involved in a conflict with bird lovers.',
      'She was charged with mistreating animals.',
      'She was on bad terms with her neighbors.',
      'She was accused of violating a city law.',
    ],
    answer: 3,
    letter: 'D',
  },
  {
    label: 'Question 2',
    text: 'What did the director of the city administration say at the end of the news report?',
    options: [
      'It will take time to solve the rat problem.',
      'All wild animals should be well protected.',
      'The woman was not to blame for the situation.',
      'No one should go unpunished for violating law.',
    ],
    answer: 0,
    letter: 'A',
  },
];

const transcript = [
  {
    en: [
      { text: 'A woman was charged with allegedly violating a Rhode Island city law against feeding wild animals. ', q: 'Q1', hl: true },
      { text: "The 55-year-old woman's neighbors blame her for making the area's rat problem worse." },
    ],
    cn: '一名女子被指控涉嫌违反罗德岛州某市禁止喂食野生动物的法律。这名55岁女子的邻居指责她加剧了该地区的老鼠问题。',
  },
  {
    en: [{ text: "Newly installed cameras captured several rats active in the middle of the day. Neighbors say that it's even worse during the night." }],
    cn: '新安装的摄像头拍摄到数只老鼠在白天活动。邻居们表示夜间情况更加严重。',
  },
  {
    en: [{ text: "The woman and her parents, who own the home, told reporters that she's being charged for feeding birds." }],
    cn: '这名女子及其拥有该房产的父母告诉记者，她被指控的原因是喂鸟。',
  },
  {
    en: [{ text: '"Who would have known just loving animals gets you that much trouble," she said.' }],
    cn: '她说："谁能想到仅仅是喜爱动物就会惹来这么大的麻烦。"',
  },
  {
    en: [{ text: "It is prohibited to feed any wild animals including birds in Rhode Island City. Nevertheless, while the woman's intention was to feed birds, it is clear that rats were also benefiting." }],
    cn: '在罗德岛市，禁止喂食包括鸟类在内的任何野生动物。然而，尽管该女子的本意是喂鸟，但显然老鼠也从中受益。',
  },
  {
    en: [
      { text: "Anthony Moretti, director of the city administration, said he saw more than 20 rats near the woman's home. " },
      { text: 'He said it will take months to get the problem under control.', q: 'Q2', hl: true },
    ],
    cn: '市政管理负责人安东尼·莫雷蒂说，他在这位女士家附近看到了20多只老鼠。他说要把问题控制住还需要几个月时间。',
  },
];

// ================= 工具函数 =================
function addTitle(slide, title, subtitle) {
  slide.addText(title, { x: ML, y: 0.32, w: CW, h: 0.62, fontSize: 30, bold: true, color: C.navy, fontFace: FONT_CN, charSpacing: 1 });
  slide.addText(subtitle, { x: ML, y: 0.98, w: CW, h: 0.34, fontSize: 13, color: C.muted, fontFace: FONT_CN });
}

function addBanner(slide, text, fill, txtColor) {
  slide.addShape(pres.ShapeType.roundRect, { x: ML, y: 1.5, w: CW, h: 0.78, rectRadius: 0.08, fill: { color: fill }, line: { color: C.line, width: 1 } });
  slide.addText(text, { x: ML + 0.28, y: 1.5, w: CW - 0.56, h: 0.78, valign: 'middle', align: 'center', fontSize: 15, bold: true, color: txtColor, fontFace: FONT_CN });
}

function renderQuestionCard(slide, q, x, y, w, h, showAnswer) {
  slide.addShape(pres.ShapeType.roundRect, { x, y, w, h, rectRadius: 0.06, fill: { color: C.card }, line: { color: C.line, width: 1 } });
  const pad = 0.28;
  const tx = x + pad, tw = w - pad * 2;
  slide.addText(q.label.toUpperCase(), { x: tx, y: y + 0.2, w: tw, h: 0.3, fontSize: 12, bold: true, color: C.amber, fontFace: FONT, charSpacing: 2 });
  slide.addText(q.text, { x: tx, y: y + 0.5, w: tw, h: 0.9, fontSize: 14, bold: true, color: C.ink, fontFace: FONT, valign: 'top' });
  const letters = ['A', 'B', 'C', 'D'];
  const optH = 0.5, optGap = 0.09, optTop = y + 1.52;
  q.options.forEach((opt, i) => {
    const oy = optTop + i * (optH + optGap);
    const ok = showAnswer && i === q.answer;
    if (ok) {
      slide.addShape(pres.ShapeType.roundRect, { x: tx, y: oy, w: tw, h: optH, rectRadius: 0.05, fill: { color: C.highlight }, line: { color: C.amber, width: 1 } });
    }
    slide.addText([
      { text: (ok ? '✓ ' : '') + letters[i] + ') ', options: { bold: true, color: ok ? C.navy : C.muted, fontFace: FONT } },
      { text: opt, options: { color: ok ? C.navy : C.ink, bold: ok, fontFace: FONT } },
    ], { x: tx + 0.14, y: oy, w: tw - 0.28, h: optH, valign: 'middle', fontSize: 12 });
  });
}

// ================= 第 1 页：重点词汇 =================
const s1 = pres.addSlide();
s1.background = { color: C.white };
addTitle(s1, '重点词汇 · Key Vocabulary', '2023 年 6 月 CET-4 第一套 · News Report 1（Q1–Q2）');

const cols = 3, rows = 4;
const gapX = 0.22, gapY = 0.18;
const cardW = (CW - (cols - 1) * gapX) / cols;
const cardH = 1.18, topY = 1.62;
vocab.forEach((item, i) => {
  const r = Math.floor(i / cols), c = i % cols;
  const x = ML + c * (cardW + gapX);
  const y = topY + r * (cardH + gapY);
  s1.addShape(pres.ShapeType.roundRect, { x, y, w: cardW, h: cardH, rectRadius: 0.08, fill: { color: C.card }, line: { color: C.line, width: 1 } });
  s1.addText([
    { text: item[0], options: { bold: true, color: C.navy, fontSize: 13, fontFace: FONT, breakLine: true } },
    { text: item[1], options: { color: C.muted, fontSize: 11, fontFace: FONT_CN } },
  ], { x: x + 0.18, y: y + 0.12, w: cardW - 0.36, h: cardH - 0.24, valign: 'middle', align: 'left' });
});

// ================= 第 2 页：题目 + 录音 =================
const s2 = pres.addSlide();
s2.background = { color: C.white };
addTitle(s2, '听力题目 · Listening', '先听录音，再作答 Q1 & Q2');

// 录音条
s2.addShape(pres.ShapeType.roundRect, { x: ML, y: 1.5, w: CW, h: 0.78, rectRadius: 0.08, fill: { color: C.card }, line: { color: C.navy, width: 1.2 } });
s2.addText('▶ 点击播放录音 · News Report 1（Q1–Q2）', { x: ML + 0.28, y: 1.5, w: CW - 1.6, h: 0.78, valign: 'middle', fontSize: 15, bold: true, color: C.navy, fontFace: FONT_CN });
s2.addMedia({ type: 'audio', path: AUDIO, x: ML + CW - 0.92, y: 1.54, w: 0.7, h: 0.7 });

const qCardW = (CW - 0.25) / 2, qCardH = 4.2, qTop = 2.5;
renderQuestionCard(s2, questions[0], ML, qTop, qCardW, qCardH, false);
renderQuestionCard(s2, questions[1], ML + qCardW + 0.25, qTop, qCardW, qCardH, false);
s2.addNotes('先播放录音（News Report 1）。学生听完后作答 Q1、Q2。');

// ================= 第 3 页：答案 =================
const s3 = pres.addSlide();
s3.background = { color: C.white };
addTitle(s3, '听力答案 · Answer Key', '黄色高亮为正确答案');
addBanner(s3, 'Q1 → D    ·    Q2 → A', 'FBE9C0', C.navy);
renderQuestionCard(s3, questions[0], ML, qTop, qCardW, qCardH, true);
renderQuestionCard(s3, questions[1], ML + qCardW + 0.25, qTop, qCardW, qCardH, true);
s3.addNotes(
  'Q1 → D：导语句即答案。\n' +
  '替换：was charged with ≈ was accused of（charge ≈ accuse 同义替换）。\n' +
  'Q2 → A：末段官员引语。\n' +
  '替换：it will take months ≈ time；under control ≈ solve。'
);

// ================= 第 4 页：听力原文（答案标出）=================
const s4 = pres.addSlide();
s4.background = { color: C.white };
addTitle(s4, '听力原文 · Transcript', '黄色高亮句 = Q1 / Q2 的答案依据');

const paraH = 0.9, paraTop = 1.55;
transcript.forEach((para, i) => {
  const y = paraTop + i * paraH;
  const runs = [];
  para.en.forEach((seg) => {
    if (seg.q) runs.push({ text: seg.q + ' → ', options: { bold: true, color: C.tag, fontSize: 11, fontFace: FONT } });
    runs.push({ text: seg.text, options: seg.hl ? { highlight: C.highlight, bold: true } : {} });
  });
  runs[runs.length - 1].options.breakLine = true;
  runs.push({ text: para.cn, options: { color: C.muted, fontSize: 10.5, fontFace: FONT_CN } });
  s4.addText(runs, { x: ML, y, w: CW, h: paraH, valign: 'top', fontSize: 13, color: C.ink, fontFace: FONT, align: 'left', lineSpacingMultiple: 1.05 });
});
s4.addNotes('原文共 6 段。第一段首句为 Q1 答案；末段第二句为 Q2 答案。');

// ================= 输出 =================
pres.writeFile({ fileName: OUT }).then((f) => {
  console.log('DONE:', f);
}).catch((e) => {
  console.error('ERROR:', e);
  process.exit(1);
});
