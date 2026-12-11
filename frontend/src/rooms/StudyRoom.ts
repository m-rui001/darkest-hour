// 书房：唐宁街十号 · 首相私人书房。
//
// 构图：主视图在 1536×780 / 22px 下零滚动；四个独立子页各自拥有固定返回顶栏与宽敞内容区。
import type { ChartPoint, Episode, MeaningSources, Phase, ScheduleBlock, State, TreatmentDef } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h, type Child } from '../dom';
import { icon } from '../ui/icons';
import { fmtSigned, levelOf, parseDate } from '../util/format';
import { scheduleStats } from '../mockReducer';
import { playEffectsOf, windowChip } from '../util/v2';
import { dayStressOf, treatmentsOf } from '../util/treatments';

const INK = '#1a1714';
const CREAM = '#efe6d2';   // 书房是深色底：圆盘外侧的标签得用浅色，不能用墨色
const BRASS = '#b08d3e';
const GOLD = '#c9a24a';
const RED = '#a3221a';
const SANS = '"Source Han Sans SC","Noto Sans SC","PingFang SC","Microsoft YaHei",sans-serif';
const SERIF = '"Source Han Serif SC","Noto Serif SC","Songti SC",serif';

const EP_ZH: Record<Episode, string> = {
  euthymia: '正常', prodrome_mania: '躁狂前驱', prodrome_depression: '抑郁前驱',
  hypomania: '轻躁狂', mania: '躁狂', depression: '抑郁', mixed: '混合', recovery: '恢复', psychotic: '精神病性',
};

/** 波形图底色带：每种临床相位的竖向色带（null = 不画）。 */
const EP_BAND: Record<Episode, string | null> = {
  euthymia: null, recovery: 'rgba(44,74,59,0.18)',
  prodrome_mania: 'rgba(201,162,74,0.16)', prodrome_depression: 'rgba(58,66,72,0.16)',
  hypomania: 'rgba(201,162,74,0.4)', mania: 'rgba(201,162,74,0.6)',
  depression: 'rgba(58,66,72,0.38)', mixed: 'rgba(90,110,130,0.4)',
  psychotic: 'rgba(140,28,19,0.45)',
};

const MEANING_KEYS: (keyof MeaningSources)[] = ['destiny', 'duty', 'family', 'civilization', 'art', 'friendship'];
const MEANING_ZH: Record<keyof MeaningSources, string> = {
  destiny: '命运', duty: '责任', family: '家庭', civilization: '信念', art: '艺术', friendship: '友谊',
};

/** 六维的一句话含义：罗盘下方的小字说明。 */
const MEANING_WHY = '你为什么而战：命运（自认天选之人）· 责任（战时首相的职守）· 家庭 · 信念（为文明而战）· 艺术 · 友谊';

/** 后端快照里的"最近 30 天变化 + 归因"（types.ts 未声明，这里用宽松类型读）。 */
type MeaningDelta = { delta?: number; reason?: string; day?: number };
type MeaningExtra = {
  meaning_sources_delta?: Partial<Record<keyof MeaningSources, MeaningDelta>>;
  meaning_sources_base?: Partial<Record<keyof MeaningSources, number>>;
};
function meaningExtra(m: unknown): MeaningExtra {
  return (m ?? {}) as MeaningExtra;
}
function esc(s: string): string {
  return s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
}

/** 算作"办公"的活动：批示、参谋长会议、内阁、案头、夜间工作。 */
const WORK_ACTS = new Set(['work', 'box', 'cos', 'cabinet', 'night_work']);
const ACT_COLORS = ['#b08d3e', '#2c4a3b', '#16263d', '#8c1c13', '#3a4248', '#7fa07a', '#6f8fb3', '#c98a86', '#a3221a', '#8a94a6', '#c9a24a', '#5b6166'];

/** 四时段在 24 小时轴上的区间（与后端 phase_clock 的钟点一致）。 */
const SPANS: { phase: Phase; label: string; from: number; to: number }[] = [
  { phase: 'morning', label: '晨', from: 8, to: 12 },
  { phase: 'day', label: '昼', from: 12, to: 18 },
  { phase: 'evening', label: '暮', from: 18, to: 23 },
  { phase: 'night', label: '夜', from: 23, to: 8 },
];

function clamp01(v: number): number {
  return Math.max(0, Math.min(1, v));
}
function pct(v: number): number {
  return Math.round(clamp01(v) * 100);
}
function norm(hour: number): number {
  return ((hour % 24) + 24) % 24;
}
function hh(hour: number): string {
  return `${String(Math.round(norm(hour))).padStart(2, '0')}:00`;
}
/** 一段有多长（跨午夜也算）。 */
function blockLen(b: ScheduleBlock): number {
  const d = (b.end - b.start + 24) % 24;
  return d <= 0 ? 1 : d;
}
function activityColor(id: string, list: { id: string }[]): string {
  const i = list.findIndex((a) => a.id === id);
  return ACT_COLORS[(i < 0 ? 0 : i) % ACT_COLORS.length];
}
function actZh(id: string, list: { id: string; zh: string }[]): string {
  return list.find((a) => a.id === id)?.zh ?? id;
}
/** 某一钟点落在哪一段里（跨午夜也算）；没有覆盖就是 null。 */
function coverOf(blocks: ScheduleBlock[], hour: number): ScheduleBlock | null {
  for (const b of blocks) {
    if (norm(hour - b.start) < blockLen(b)) return b;
  }
  return null;
}

interface DraftStats {
  work: number; sleep: number; night: number;
  regularity: number; perPhase: number;
  /** 晨 / 昼 / 暮 / 夜 各自的办公小时数 */
  byPhase: number[];
}

/** 一份作息换来什么：办公 / 睡眠 / 熬夜小时、规律度，以及四时段各能办公几小时。 */
function statsOf(blocks: ScheduleBlock[], need: number): DraftStats {
  const st = scheduleStats({ schedule: { blocks, sleep_need: need } } as unknown as State);
  const byPhase = SPANS.map((sp) => {
    let n = 0;
    const len = (sp.to - sp.from + 24) % 24;
    for (let i = 0; i < len; i++) {
      const b = coverOf(blocks, norm(sp.from + i));
      if (b && WORK_ACTS.has(b.activity)) n++;
    }
    return n;
  });
  return { work: st.work, sleep: st.sleep, night: st.night, regularity: st.regularity, perPhase: st.perPhase, byPhase };
}

/** 面板：书房统一的深色木框 + 黄铜标题条。 */
function panel(title: string, ico: string, note: string | null, cls: string, ...body: Child[]): HTMLElement {
  return h(
    'section.spanel',
    { class: cls },
    h('header.spanel__head', null,
      h('span.spanel__icon', null, icon(ico)),
      h('h3.spanel__title', null, title),
      note ? h('span.spanel__note', null, note) : null),
    h('div.spanel__body', null, body),
  );
}

// ---------------------------------------------------------------- 主视图：心境总览
type Tone = 'ok' | 'warn' | 'bad';

function tone(v: number, warnBelow = 40, okAbove = 60): Tone {
  const l = levelOf(v, warnBelow, okAbove);
  return l === 'ok' ? 'ok' : l === 'bad' ? 'bad' : 'warn';
}

/** 今日压力：异态负荷 + 睡眠债 + 疲惫。 */
function tile(k: string, v: string, sub: string, meter: number, level: Tone): HTMLElement {
  return h(
    'div.ovtile',
    { dataset: { tone: level } },
    h('span.ovtile__k', null, k),
    h('span.ovtile__v.t-num', null, v),
    h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, meter))}%` })),
    h('span.ovtile__sub', null, sub),
  );
}

function overview(s: State): HTMLElement {
  const m = s.mind;
  const stress = dayStressOf(s) / 100;
  const sleep = s.body.last_sleep;
  const need = Math.max(4, s.schedule.sleep_need || 7.5);
  const effect = playEffectsOf(s)[0];
  return h(
    'div.study-overview',
    null,
    h(
      'div.ovphase',
      { dataset: { tone: episodeTone(m.episode) } },
      h('span.ovphase__k', null, '临床相位'),
      h('span.ovphase__v', null, m.episode_zh || EP_ZH[m.episode] || m.episode),
      h('span.ovphase__sub.t-num', null, m.episode_days > 0 ? `第 ${m.episode_days} 天` : '今天刚起头'),
      h('span.ovphase__sev.t-num', null, `严重度 ${pct(m.severity)}%`),
      m.prodrome > 0.05 ? h('span.ovphase__pro.t-num', null, `前驱 ${pct(m.prodrome)}%`) : null,
      m.rapid_cycling ? h('span.chip.stag--bad', null, '快速循环') : null,
      m.psychosis ? h('span.chip.stag--bad', null, '精神病性症状') : null,
      m.mixed ? h('span.chip.stag--bad', null, '混合特征') : null,
    ),
    h(
      'div.ovtiles',
      null,
      tile('今日压力', `${Math.round(stress * 100)}%`, stress > 0.6 ? '已经压到肩上' : stress > 0.35 ? '还扛得住' : '今天不算紧', stress * 100, stress > 0.6 ? 'bad' : stress > 0.35 ? 'warn' : 'ok'),
      tile('精力', `${pct(s.body.energy)}%`, `行动位 ${m.slots} / ${m.slots_max}`, pct(s.body.energy), tone(pct(s.body.energy), 35, 60)),
      tile('昨夜睡眠', `${sleep.hours.toFixed(1)} 小时`, `${sleep.bedtime} – ${sleep.wake} · 质量 ${pct(sleep.quality)}%`, Math.min(100, (sleep.hours / need) * 100), sleep.hours >= need ? 'ok' : sleep.hours >= need - 1.5 ? 'warn' : 'bad'),
      tile('规律度', `${pct(m.regularity)}%`, `睡眠债 ${m.sleep_debt.toFixed(1)} 小时`, pct(m.regularity), tone(pct(m.regularity))),
    ),
    h(
      'div.playfx.playfx--single',
      { role: 'list', 'aria-label': '当前心境的玩法效应' },
      h('span.playfx__title', null, '心境玩法'),
      effect
        ? h('span.playfx__item', { role: 'listitem', dataset: { tone: effect.tone } },
          h('b', null, effect.tone === 'good' ? '增益' : effect.tone === 'warn' ? '警示' : '代价'),
          h('span', null, effect.text))
        : h('span.playfx__item', { role: 'listitem' }, h('b', null, '提示'), h('span', null, '当前没有额外的心境玩法效应。')),
    ),
  );
}

/** 临床相位的语义色：正常 / 恢复 = 绿，前驱与轻躁狂 = 黄，其余 = 红。 */
function episodeTone(ep: Episode): Tone {
  if (ep === 'euthymia' || ep === 'recovery') return 'ok';
  if (ep === 'hypomania' || ep === 'prodrome_mania' || ep === 'prodrome_depression') return 'warn';
  return 'bad';
}

type StudyView = 'home' | 'mood' | 'schedule' | 'clinic' | 'meaning';

function entryCard(
  title: string,
  ico: string,
  stats: [string, string][],
  description: string,
  onOpen: () => void,
): HTMLElement {
  return h(
    'button.study-card',
    { type: 'button', onClick: onOpen },
    h('span.study-card__head', null,
      h('span.study-card__icon', null, icon(ico)),
      h('span.study-card__title', null, title),
      h('span.study-card__go', null, '进入 →')),
    h('span.study-card__stats', null, stats.map(([label, value]) =>
      h('span.study-card__stat', null,
        h('span.study-card__stat-k', null, label),
        h('span.study-card__stat-v.t-num', null, value)))),
    h('span.study-card__desc.t-kai', null, description),
  );
}

function homeCards(s: State, open: (view: StudyView) => void): HTMLElement {
  const m = s.mind;
  const chart = m.chart ?? [];
  const up = chart.filter((point) => point.ep === 'hypomania' || point.ep === 'mania' || point.ep === 'prodrome_mania').length;
  const down = chart.filter((point) => point.ep === 'depression' || point.ep === 'mixed' || point.ep === 'prodrome_depression').length;
  const need = Math.max(4, s.schedule.sleep_need || 7.5);
  const schedule = statsOf(s.schedule.blocks, need);
  const treatments = treatmentsOf(s);
  const available = treatments.filter((treatment) => treatment.available).length;
  const meanings = MEANING_KEYS.map((key) => ({ key, value: clamp01(m.meaning_sources[key] ?? 0) })).sort((a, b) => b.value - a.value);
  const average = meanings.reduce((sum, item) => sum + item.value, 0) / meanings.length;
  return h(
    'div.study-home__cards',
    null,
    entryCard('情绪档案（近 90 天）', 'quill', [
      ['当前相位', m.episode_zh || EP_ZH[m.episode] || m.episode],
      ['波形', `躁狂 ${up} · 抑郁 ${down}`],
      ['先兆', `${m.warning_signs?.length ?? 0} 项`],
    ], '查看大图波形、临床阶段色带与先兆记录。', () => open('mood')),
    entryCard('今日作息', 'clock', [
      ['办公', `${schedule.work} 小时`],
      ['睡眠', `${schedule.sleep} 小时`],
      ['规律度', `${pct(schedule.regularity)}%`],
    ], '用钟盘、时间轴与三套方案调整 24 小时作息。', () => open('schedule')),
    entryCard('莫兰诊室与习惯', 'report', [
      ['可用治疗', `${available} / ${treatments.length}`],
      ['本段时间', `${Math.max(0, s.hours_left ?? 0)} 小时`],
      ['个人应对', m.coping_used ? '今天已用' : '今天可用'],
    ], '管理处方药、治疗安排与个人习惯。', () => open('clinic')),
    entryCard('精神支柱', 'study', [
      ['最强支点', `${MEANING_ZH[meanings[0].key]} ${pct(meanings[0].value)}%`],
      ['六维均值', `${pct(average)}%`],
      ['最低支点', `${MEANING_ZH[meanings[meanings.length - 1].key]} ${pct(meanings[meanings.length - 1].value)}%`],
    ], '查看六维意义罗盘与当前支点解读。', () => open('meaning')),
  );
}

// ---------------------------------------------------------------- 情绪档案：90 天墨水波形
/** 手绘墨水波形：底色带 = 临床相位；线上方填金、线下方填抑郁阴影；虚线 = 激活度。 */
function MoodChart(): Component {
  const canvas = h('canvas.mood__canvas', { 'aria-label': '近 90 天情绪波形' }) as HTMLCanvasElement;
  const tip = h('div.mood__tip', { hidden: true });
  const legend = h('div.mood__legend');
  const read = h('div.mread');
  const el = h('div.mood', null, canvas, tip, legend, read);
  const ctx = canvas.getContext('2d');
  let size = { w: 0, h: 0, dpr: 1 };
  let pts: ChartPoint[] = [];
  let hoverIdx = -1;
  let raf = 0;

  const PAD = { l: 40, r: 16, t: 14, b: 24 };

  function resize(): void {
    const rect = canvas.getBoundingClientRect();
    if (rect.width < 2) return;
    const dpr = Math.min(2, window.devicePixelRatio || 1);
    size = { w: rect.width, h: rect.height, dpr };
    canvas.width = Math.round(rect.width * dpr);
    canvas.height = Math.round(rect.height * dpr);
    schedule();
  }
  function schedule(): void {
    if (raf) return;
    raf = requestAnimationFrame(() => { raf = 0; draw(); });
  }

  const plot = (): { x: number; y: number; w: number; h: number } => ({ x: PAD.l, y: PAD.t, w: Math.max(10, size.w - PAD.l - PAD.r), h: Math.max(10, size.h - PAD.t - PAD.b) });
  const xOf = (i: number, n: number): number => {
    const p = plot();
    return n <= 1 ? p.x : p.x + (i / (n - 1)) * p.w;
  };
  const yOf = (v: number): number => {
    const p = plot();
    return p.y + p.h / 2 - v * (p.h / 2);
  };
  const yOfAct = (a: number): number => {
    const p = plot();
    return p.y + p.h - clamp01(a) * p.h;
  };

  function areaPath(): void {
    if (!ctx) return;
    const n = pts.length;
    const zeroY = yOf(0);
    ctx.beginPath();
    ctx.moveTo(xOf(0, n), zeroY);
    for (let i = 0; i < n; i++) ctx.lineTo(xOf(i, n), yOf(pts[i].v));
    ctx.lineTo(xOf(n - 1, n), zeroY);
    ctx.closePath();
  }

  function draw(): void {
    if (!ctx || size.w < 2) return;
    const { w, h, dpr } = size;
    const p = plot();
    const n = pts.length;
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);
    if (!n) return;
    const zeroY = yOf(0);

    // 底：羊皮纸
    ctx.fillStyle = 'rgba(239,230,210,0.55)';
    ctx.fillRect(p.x, p.y, p.w, p.h);

    // 临床相位色带
    const step = n > 1 ? p.w / (n - 1) : p.w;
    for (let i = 0; i < n; i++) {
      const band = EP_BAND[pts[i].ep];
      if (!band) continue;
      const x0 = Math.max(p.x, xOf(i, n) - step / 2);
      const x1 = Math.min(p.x + p.w, xOf(i, n) + step / 2);
      ctx.fillStyle = band;
      ctx.fillRect(x0, p.y, Math.max(1, x1 - x0), p.h);
    }

    // 线上方填金（躁狂一侧），线下方填抑郁阴影（抑郁一侧）
    ctx.save();
    ctx.beginPath(); ctx.rect(p.x, p.y, p.w, Math.max(0, zeroY - p.y)); ctx.clip();
    areaPath(); ctx.fillStyle = 'rgba(201,162,74,0.24)'; ctx.fill();
    ctx.restore();
    ctx.save();
    ctx.beginPath(); ctx.rect(p.x, zeroY, p.w, Math.max(0, p.y + p.h - zeroY)); ctx.clip();
    areaPath(); ctx.fillStyle = 'rgba(58,66,72,0.36)'; ctx.fill();
    ctx.restore();

    // 淡墨格
    ctx.strokeStyle = 'rgba(26,23,20,0.14)';
    ctx.lineWidth = 1;
    for (const v of [-1, -0.5, 0, 0.5, 1]) {
      ctx.beginPath();
      ctx.setLineDash(v === 0 ? [4, 4] : []);
      ctx.moveTo(p.x, yOf(v));
      ctx.lineTo(p.x + p.w, yOf(v));
      ctx.stroke();
    }
    ctx.setLineDash([]);
    ctx.fillStyle = 'rgba(26,23,20,0.62)';
    ctx.font = `11px ${SANS}`;
    ctx.textAlign = 'right';
    ctx.textBaseline = 'middle';
    ctx.fillText('+1', p.x - 6, yOf(1));
    ctx.fillText('+0.5', p.x - 6, yOf(0.5));
    ctx.fillText('0', p.x - 6, zeroY);
    ctx.fillText('−0.5', p.x - 6, yOf(-0.5));
    ctx.fillText('−1', p.x - 6, yOf(-1));

    // 激活度：细虚线
    ctx.strokeStyle = 'rgba(22,38,61,0.55)';
    ctx.lineWidth = 1.2;
    ctx.setLineDash([3, 3]);
    ctx.beginPath();
    for (let i = 0; i < n; i++) {
      const x = xOf(i, n), y = yOfAct(pts[i].a);
      if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
    }
    ctx.stroke();
    ctx.setLineDash([]);

    // 效价：墨线，画两遍错开半像素，像钢笔来回描过
    for (const dx of [0, 0.7]) {
      ctx.strokeStyle = dx ? 'rgba(26,23,20,0.35)' : INK;
      ctx.lineWidth = dx ? 1 : 2;
      ctx.lineJoin = 'round';
      ctx.beginPath();
      for (let i = 0; i < n; i++) {
        const x = xOf(i, n) + dx, y = yOf(pts[i].v) + (dx ? 0.6 : 0);
        if (i === 0) ctx.moveTo(x, y); else ctx.lineTo(x, y);
      }
      ctx.stroke();
    }

    // 今天
    const lx = xOf(n - 1, n), ly = yOf(pts[n - 1].v);
    ctx.fillStyle = 'rgba(239,230,210,0.95)';
    ctx.beginPath(); ctx.arc(lx, ly, 7, 0, Math.PI * 2); ctx.fill();
    ctx.fillStyle = BRASS;
    ctx.beginPath(); ctx.arc(lx, ly, 4.2, 0, Math.PI * 2); ctx.fill();
    ctx.strokeStyle = INK; ctx.lineWidth = 1.2; ctx.stroke();

    // 悬停
    if (hoverIdx >= 0 && hoverIdx < n) {
      const x = xOf(hoverIdx, n);
      ctx.strokeStyle = 'rgba(26,23,20,0.45)';
      ctx.lineWidth = 1;
      ctx.beginPath(); ctx.moveTo(x, p.y); ctx.lineTo(x, p.y + p.h); ctx.stroke();
      ctx.fillStyle = RED;
      ctx.beginPath(); ctx.arc(x, yOf(pts[hoverIdx].v), 4, 0, Math.PI * 2); ctx.fill();
      ctx.strokeStyle = INK; ctx.stroke();
    }

    // 日期刻度：按可用宽度定，窄面板里少画几个
    ctx.fillStyle = 'rgba(26,23,20,0.62)';
    ctx.font = `11px ${SANS}`;
    ctx.textBaseline = 'top';
    const maxTicks = Math.max(2, Math.floor(p.w / 58));
    const every = Math.max(1, Math.ceil(n / maxTicks));
    for (let i = 0; i < n; i += every) {
      ctx.textAlign = i === 0 ? 'left' : (i + every >= n ? 'right' : 'center');
      const d = parseDate(pts[i].d);
      ctx.fillText(`${d.month}月${d.day}日`, xOf(i, n), p.y + p.h + 6);
    }
  }

  function setRead(i: number): void {
    const pt = pts[i];
    if (!pt) return;
    const d = parseDate(pt.d);
    const last = pts.length - 1;
    memo(read, `${i}|${pts.length}|${pt.d}|${pt.v}|${pt.a}|${pt.ep}`, () => [
      h('span.mread__d.t-num', null, `${d.month}月${d.day}日`),
      h('span.mread__k', null, '效价'), h('b.t-num', null, fmtSigned(pt.v)),
      h('span.mread__k', null, '激活'), h('b.t-num', null, pt.a.toFixed(2)),
      h('span.mread__k', null, '状态'), h('b', null, EP_ZH[pt.ep] ?? pt.ep),
      i === last ? h('span.mread__now', null, '今天') : h('span.mread__now', null, `第 ${i - last} 天`),
    ]);
  }

  canvas.addEventListener('pointermove', (ev) => {
    const n = pts.length;
    if (!n) return;
    const rect = canvas.getBoundingClientRect();
    const p = plot();
    const t = (ev.clientX - rect.left - p.x) / p.w;
    const idx = Math.max(0, Math.min(n - 1, Math.round(t * (n - 1))));
    if (idx !== hoverIdx) { hoverIdx = idx; schedule(); }
    const pt = pts[idx];
    tip.textContent = '';
    tip.append(
      h('div.mood__tip-d.t-num', null, pt.d),
      h('div.mood__tip-row', null, h('span', null, '效价'), h('b.t-num', null, fmtSigned(pt.v))),
      h('div.mood__tip-row', null, h('span', null, '激活'), h('b.t-num', null, pt.a.toFixed(2))),
      h('div.mood__tip-row', null, h('span', null, '状态'), h('b', null, EP_ZH[pt.ep] ?? pt.ep)),
    );
    tip.hidden = false;
    const tw = tip.offsetWidth || 150;
    let left = ev.clientX - rect.left + 14;
    if (left + tw > rect.width - 6) left = ev.clientX - rect.left - tw - 14;
    tip.style.left = `${Math.max(6, left)}px`;
    tip.style.top = `${Math.max(6, ev.clientY - rect.top - 10)}px`;
    setRead(idx);
  });
  canvas.addEventListener('pointerleave', () => {
    hoverIdx = -1;
    tip.hidden = true;
    setRead(pts.length - 1);
    schedule();
  });

  new ResizeObserver(() => resize()).observe(canvas);

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      pts = s.mind.chart ?? [];
      if (!size.w) resize();
      memo(legend, String(pts.length), () => {
        const up = pts.filter((p) => p.ep === 'hypomania' || p.ep === 'mania' || p.ep === 'prodrome_mania').length;
        const down = pts.filter((p) => p.ep === 'depression' || p.ep === 'mixed' || p.ep === 'prodrome_depression').length;
        return [
          h('span.mood__lg', null, h('i.mood__lg-line'), '效价'),
          h('span.mood__lg', null, h('i.mood__lg-dash'), '激活度'),
          h('span.mood__lg', null, h('i.mood__lg-band'), '躁狂金带'),
          h('span.mood__lg', null, h('i', { style: 'background:rgba(58,66,72,0.4)' }), '抑郁 / 混合'),
          h('span.mood__lg', null, h('i', { style: 'background:rgba(140,28,19,0.45)' }), '精神病性'),
          h('span.mood__lg.t-num', null, `近 ${pts.length} 天：躁狂 ${up} 天 · 抑郁 ${down} 天`),
        ];
      });
      setRead(hoverIdx >= 0 && hoverIdx < pts.length ? hoverIdx : pts.length - 1);
      schedule();
    },
  };
}// ---------------------------------------------------------------- 左栏：六维意义罗盘
const SVG_NS = 'http://www.w3.org/2000/svg';

/** 罗盘：外圈黄铜双环 + 24 格刻度，六根轴，珐琅多边形。 */
function compass(src: MeaningSources, extra: MeaningExtra = {}): SVGSVGElement {
  // 画布比圆盘宽出一圈：左右四个斜向标签（责任 / 家庭 / 友谊 / 艺术）靠边对齐、朝外延伸，
  // 绝不压到外环（半径 R+13）；上下两个（命运 / 信念）居中，留 6 单位净空。
  const CX = 160, CY = 140, R = 70, W = 320, H = 280;
  const ang = (i: number): number => -Math.PI / 2 + (i / MEANING_KEYS.length) * Math.PI * 2;
  const pt = (i: number, r: number): [number, number] => [CX + Math.cos(ang(i)) * r, CY + Math.sin(ang(i)) * r];

  let rings = `<circle cx="${CX}" cy="${CY}" r="${R + 13}" fill="rgba(239,230,210,0.55)" stroke="${BRASS}" stroke-width="2"/>` +
    `<circle cx="${CX}" cy="${CY}" r="${R + 9}" fill="none" stroke="rgba(176,141,62,0.55)" stroke-width="1"/>`;
  for (const k of [0.25, 0.5, 0.75, 1]) {
    rings += `<circle cx="${CX}" cy="${CY}" r="${(R * k).toFixed(1)}" fill="none" stroke="rgba(26,23,20,${k === 1 ? 0.32 : 0.14})" stroke-width="1"/>`;
  }
  let ticks = '';
  for (let t = 0; t < 24; t++) {
    const a = (t / 24) * Math.PI * 2;
    const r0 = R + 9, r1 = R + (t % 4 === 0 ? 13 : 11);
    ticks += `<line x1="${(CX + Math.cos(a) * r0).toFixed(1)}" y1="${(CY + Math.sin(a) * r0).toFixed(1)}" x2="${(CX + Math.cos(a) * r1).toFixed(1)}" y2="${(CY + Math.sin(a) * r1).toFixed(1)}" stroke="rgba(26,23,20,0.4)" stroke-width="1"/>`;
  }
  let axes = '';
  MEANING_KEYS.forEach((_, i) => {
    const [x, y] = pt(i, R);
    axes += `<line x1="${CX}" y1="${CY}" x2="${x.toFixed(1)}" y2="${y.toFixed(1)}" stroke="rgba(26,23,20,0.24)" stroke-width="1"/>`;
  });
  const poly = MEANING_KEYS.map((k, i) => {
    const [x, y] = pt(i, R * clamp01(src[k] ?? 0));
    return `${x.toFixed(1)},${y.toFixed(1)}`;
  }).join(' ');
  const dots = MEANING_KEYS.map((k, i) => {
    const [x, y] = pt(i, R * clamp01(src[k] ?? 0));
    return `<circle cx="${x.toFixed(1)}" cy="${y.toFixed(1)}" r="3.2" fill="${RED}" stroke="${INK}" stroke-width="1"/>`;
  }).join('');
  // 轴名清晰、数值淡色：数字只是刻度读数，不是"满分暗示"。
  // 靠边对齐（start / end）让斜向标签整体朝外，横向再长也不会啃进圆盘。
  const labels = MEANING_KEYS.map((k, i) => {
    const a = ang(i);
    const side = Math.cos(a);
    const vertical = Math.abs(side) < 0.2;
    const [x, y] = pt(i, vertical ? R + 31 : R + 22);
    const anchor = vertical ? 'middle' : (side > 0 ? 'start' : 'end');
    const d = extra.meaning_sources_delta?.[k];
    const pts = Math.round((d?.delta ?? 0) * 100);
    // 图上只放一个箭头记号，幅度与原因留给下面的"近期变化"列表，避免标签过长
    const move = pts === 0 ? '' : (pts > 0 ? '▲' : '▼');
    const why = d?.reason?.trim() ? `因为：${d.reason.trim()}` : '最近 30 天没有明显变化';
    return `<text x="${x.toFixed(1)}" y="${y.toFixed(1)}" text-anchor="${anchor}" dominant-baseline="middle" font-size="13" font-weight="700" font-family="${SANS}" fill="${CREAM}">` +
      `${MEANING_ZH[k]} <tspan font-size="11.5" font-weight="400" fill-opacity="0.6">${Math.round((src[k] ?? 0) * 100)}</tspan>` +
      (move ? `<tspan font-size="10" fill="${pts > 0 ? '#8fbf8f' : '#d98a84'}">${move}</tspan>` : '') +
      `<title>${esc(`${MEANING_ZH[k]} ${Math.round((src[k] ?? 0) * 100)}／100　近 30 天 ${pts > 0 ? '+' : ''}${pts}　${why}`)}</title></text>`;
  }).join('');

  const el = document.createElementNS(SVG_NS, 'svg');
  el.setAttribute('viewBox', `0 0 ${W} ${H}`);
  el.setAttribute('preserveAspectRatio', 'xMidYMid meet');
  el.setAttribute('class', 'compass');
  el.setAttribute('role', 'img');
  el.setAttribute('aria-label', '意义六来源罗盘');
  el.innerHTML = rings + ticks + axes +
    `<polygon points="${poly}" fill="rgba(176,141,62,0.38)" stroke="${RED}" stroke-width="1.8" stroke-linejoin="round"/>` +
    dots + labels;
  return el;
}

/** 支点解读：把六个方向排成条，再写两句具体的话——只讲现状，不讲道理。 */
function meaningRead(src: MeaningSources, extra: MeaningExtra = {}): HTMLElement {
  const arr = MEANING_KEYS.map((k) => ({ k, v: clamp01(src[k] ?? 0) })).sort((a, b) => b.v - a.v);
  const top = arr[0];
  const second = arr[1];
  const low = arr[arr.length - 1];
  const lines: string[] = [];
  if (top.v < 0.3) {
    lines.push('六个方向都不到三成，眼下没有哪一头撑得住你。');
  } else {
    lines.push(`最稳的支点是「${MEANING_ZH[top.k]}」（${pct(top.v)}%），其次是「${MEANING_ZH[second.k]}」。`);
    if (low.v < 0.35) lines.push(`「${MEANING_ZH[low.k]}」只剩 ${pct(low.v)}%，这一头很久没有添过东西了。`);
  }
  return h(
    'div.compass__read',
    null,
    h('ul.compass__bars', null, arr.map((it) =>
      h('li.compass__bar', null,
        h('span.compass__name', null, MEANING_ZH[it.k]),
        h('span.meter', { class: `meter--${tone(pct(it.v))}` }, h('i.meter__fill', { style: `width:${Math.max(2, pct(it.v))}%` })),
        h('span.compass__v.t-num', { style: 'opacity:0.55' }, `${pct(it.v)}`)))),
    h('ul.compass__list', null, lines.map((l) => h('li.t-kai', null, l))),
    h('p.compass__why.t-kai', { style: 'font-size:var(--fs-2xs);opacity:0.72;line-height:1.55;margin:0.15rem 0 0' }, MEANING_WHY),
    meaningDelta(extra),
  );
}

/** 近期变化：最近 30 天每轴的增减（▲/▼ + 幅度）与归因。 */
function meaningDelta(extra: MeaningExtra): HTMLElement {
  const rows = MEANING_KEYS.map((k) => {
    const d = extra.meaning_sources_delta?.[k];
    const pts = Math.round((d?.delta ?? 0) * 100);
    const flat = pts === 0;
    const why = flat ? '最近 30 天没有明显变化' : (d?.reason?.trim() ? `因为：${d.reason.trim()}` : '最近 30 天没有明显变化');
    return h('li.compass__drow', {
      title: why,
      style: 'display:grid;grid-template-columns:2.6rem 2.4rem minmax(0,1fr);gap:0.35rem;align-items:baseline;font-size:var(--fs-2xs);line-height:1.5',
    },
      h('span.compass__name', null, MEANING_ZH[k]),
      h('span.t-num', { style: `font-weight:700;color:${flat ? 'rgb(var(--cream-rgb) / 0.4)' : (pts > 0 ? '#8fbf8f' : '#d98a84')}` },
        flat ? '· 0' : `${pts > 0 ? '▲' : '▼'} ${Math.abs(pts)}`),
      h('span.t-kai', { style: 'opacity:0.75;overflow:hidden;text-overflow:ellipsis;white-space:nowrap' }, why));
  });
  return h(
    'div.compass__delta',
    { style: 'display:flex;flex-direction:column;gap:0.18rem;margin-top:0.2rem' },
    h('p.compass__dhead', { style: 'font-size:var(--fs-2xs);letter-spacing:0.12em;color:var(--brass-2);margin:0' }, '近期变化 · 近 30 天'),
    h('ul.compass__dlist', { style: 'list-style:none;margin:0;padding:0;display:flex;flex-direction:column;gap:0.1rem' }, rows),
  );
}

/** 先兆：并排放在波形下面；没有就写一句"今天没有先兆"，不占地方。 */
function warnRow(s: State): Child {
  const signs = s.mind.warning_signs ?? [];
  if (!signs.length) return h('p.mood__warn.is-none.t-kai', null, '今天没有先兆。');
  return h(
    'div.mood__warn',
    null,
    h('span.mood__warn-k', null, '先兆'),
    h('div.stags', null, signs.map((w) => h('span.chip.stag--warn', null, w.zh))),
  );
}// ---------------------------------------------------------------- 右栏：24 小时作息排程器
interface Preset { id: string; label: string; hint: string; blocks: ScheduleBlock[] }

const PRESETS: Preset[] = [
  {
    id: 'office', label: '正常办公', hint: '八点起、午夜前睡：办公 9 小时，规律度约八成',
    blocks: [
      { start: 8, end: 9, activity: 'bath' }, { start: 9, end: 10, activity: 'box' }, { start: 10, end: 11, activity: 'cos' },
      { start: 11, end: 13, activity: 'cabinet' }, { start: 13, end: 14, activity: 'lunch' }, { start: 14, end: 15, activity: 'nap' },
      { start: 15, end: 18, activity: 'work' }, { start: 18, end: 19, activity: 'garden' }, { start: 19, end: 20, activity: 'dinner' },
      { start: 20, end: 22, activity: 'work' }, { start: 22, end: 23, activity: 'reading' }, { start: 23, end: 8, activity: 'sleep' },
    ],
  },
  {
    id: 'war', label: '战时通宵', hint: '把夜里也排满：办公 14 小时，规律度会掉到五成',
    blocks: [
      { start: 8, end: 9, activity: 'bath' }, { start: 9, end: 11, activity: 'box' }, { start: 11, end: 13, activity: 'cabinet' },
      { start: 13, end: 14, activity: 'lunch' }, { start: 14, end: 17, activity: 'work' }, { start: 17, end: 18, activity: 'nap' },
      { start: 18, end: 19, activity: 'dinner' }, { start: 19, end: 23, activity: 'work' }, { start: 23, end: 2, activity: 'night_work' },
      { start: 2, end: 8, activity: 'sleep' },
    ],
  },
  {
    id: 'rest', label: '医生静养', hint: '莫兰的处方：睡足十小时，办公只留 4 小时',
    blocks: [
      { start: 8, end: 9, activity: 'bath' }, { start: 9, end: 10, activity: 'box' }, { start: 10, end: 11, activity: 'cos' },
      { start: 11, end: 13, activity: 'work' }, { start: 13, end: 14, activity: 'lunch' }, { start: 14, end: 16, activity: 'nap' },
      { start: 16, end: 18, activity: 'reading' }, { start: 18, end: 19, activity: 'garden' }, { start: 19, end: 20, activity: 'dinner' },
      { start: 20, end: 22, activity: 'family' }, { start: 22, end: 8, activity: 'sleep' },
    ],
  },
];

// 草稿只活在前端：改完先预览四时段办公小时与规律度，点「应用」才发 set_schedule。
let draft: ScheduleBlock[] | null = null;
let sel = 0;
let draftSeq = 0;
let applying = false;
// 草稿所依据的后端作息签名。后端作息变了（读档、在别处改过）草稿就作废：
// 否则读档之后书房的作息表还停在上一局没提交的草稿上。
let draftBase = '';

function syncDraft(s: State): void {
  const sig = JSON.stringify(s.schedule.blocks);
  if (draft) {
    if (sig !== draftBase) { draft = null; sel = 0; draftSeq++; }
  } else {
    draftBase = sig;
  }
}

function working(s: State): ScheduleBlock[] {
  return draft ?? s.schedule.blocks;
}
function setDraft(next: ScheduleBlock[]): void {
  draft = next;
  sel = Math.max(0, Math.min(sel, next.length - 1));
  draftSeq++;
}
function clearDraft(): void {
  draft = null;
  sel = 0;
  draftSeq++;
}

function ringPath(cx: number, cy: number, r0: number, r1: number, a0: number, a1: number): string {
  const pol = (r: number, a: number): [number, number] => [cx + Math.cos(a) * r, cy + Math.sin(a) * r];
  const [x0, y0] = pol(r1, a0), [x1, y1] = pol(r1, a1), [x2, y2] = pol(r0, a1), [x3, y3] = pol(r0, a0);
  const big = a1 - a0 > Math.PI ? 1 : 0;
  return `M${x0.toFixed(2)} ${y0.toFixed(2)} A${r1} ${r1} 0 ${big} 1 ${x1.toFixed(2)} ${y1.toFixed(2)} L${x2.toFixed(2)} ${y2.toFixed(2)} A${r0} ${r0} 0 ${big} 0 ${x3.toFixed(2)} ${y3.toFixed(2)} Z`;
}

/** 钟盘：08:00 在正上方（一天从晨开始），外圈标出四个时段的起点。 */
function dial(s: State): SVGSVGElement {
  const blocks = working(s);
  const acts = s.schedule.activities;
  const C = 100, R1 = 84, R0 = 52;
  const ang = (hour: number): number => ((hour - 8) / 24) * Math.PI * 2 - Math.PI / 2;
  const arcs = blocks.map((b, i) => {
    const end = b.end <= b.start ? b.end + 24 : b.end;
    const cls = i === sel ? 'ring__arc is-sel' : 'ring__arc';
    return `<path class="${cls}" data-i="${i}" d="${ringPath(C, C, R0, R1, ang(b.start), ang(end))}" fill="${activityColor(b.activity, acts)}" stroke="#1a1714" stroke-width="1"><title>${hh(b.start)}–${hh(b.end)} ${actZh(b.activity, acts)}</title></path>`;
  }).join('');
  const phaseMarks = SPANS.map((sp) => {
    const a = ang(sp.from);
    const x = C + Math.cos(a) * (R1 + 11), y = C + Math.sin(a) * (R1 + 11);
    return `<text x="${x.toFixed(1)}" y="${y.toFixed(1)}" text-anchor="middle" dominant-baseline="middle" font-size="10" font-weight="700" font-family="${SANS}" fill="rgba(26,23,20,0.75)">${sp.label}</text>`;
  }).join('');
  const ticks = [2, 8, 14, 20].map((h0) => {
    const a = ang(h0);
    const x0 = C + Math.cos(a) * R1, y0 = C + Math.sin(a) * R1;
    const x1 = C + Math.cos(a) * (R1 + 5), y1 = C + Math.sin(a) * (R1 + 5);
    return `<line x1="${x0.toFixed(1)}" y1="${y0.toFixed(1)}" x2="${x1.toFixed(1)}" y2="${y1.toFixed(1)}" stroke="rgba(26,23,20,0.6)" stroke-width="1.4"/>`;
  }).join('');
  const st = statsOf(blocks, Math.max(4, s.schedule.sleep_need || 7.5));
  const el = document.createElementNS(SVG_NS, 'svg');
  el.setAttribute('viewBox', '0 0 200 200');
  el.setAttribute('class', 'ring');
  el.setAttribute('role', 'img');
  el.setAttribute('aria-label', '24 小时作息钟盘');
  el.innerHTML =
    `<circle cx="${C}" cy="${C}" r="${R1}" fill="none" stroke="rgba(26,23,20,0.35)" stroke-width="1"/>` +
    `<circle cx="${C}" cy="${C}" r="${R0}" fill="rgba(239,230,210,0.7)" stroke="rgba(26,23,20,0.35)" stroke-width="1"/>` +
    arcs + ticks + phaseMarks +
    `<text x="${C}" y="${C - 8}" text-anchor="middle" font-size="11" font-family="${SANS}" fill="rgba(26,23,20,0.65)">规律度</text>` +
    `<text x="${C}" y="${C + 14}" text-anchor="middle" font-size="22" font-weight="700" font-family="${SANS}" fill="#1a1714">${pct(st.regularity)}%</text>`;
  el.addEventListener('click', (ev) => {
    const t = (ev.target as Element).closest('.ring__arc');
    if (!t) return;
    sel = Number(t.getAttribute('data-i')) || 0;
    draftSeq++;
    store.emit();
  });
  return el;
}

/** 24 小时时间轴：一格一小时，色块 = 一段作息；跨午夜的段拆成两截。 */
function timeline(s: State): HTMLElement {
  const blocks = working(s);
  const acts = s.schedule.activities;
  const cells: Child[] = [];
  for (let i = 0; i < 24; i++) cells.push(h('i.tl__cell', { class: i % 2 ? 'is-odd' : '' }));
  const segs: Child[] = [];
  blocks.forEach((b, i) => {
    const pieces: [number, number][] = b.end > b.start ? [[b.start, b.end]] : [[b.start, 24], [0, b.end]];
    for (const [from, to] of pieces) {
      if (to <= from) continue;
      segs.push(h('button.tl__seg', {
        type: 'button',
        class: i === sel ? 'is-sel' : '',
        dataset: { i: String(i) },
        style: `left:${(from / 24) * 100}%;width:${((to - from) / 24) * 100}%;background:${activityColor(b.activity, acts)}`,
        title: `${hh(b.start)}–${hh(b.end)} ${actZh(b.activity, acts)}（点这一段改它）`,
        'aria-label': `${hh(b.start)} 到 ${hh(b.end)} ${actZh(b.activity, acts)}`,
        onClick: () => { sel = i; draftSeq++; store.emit(); },
      }, (to - from) >= 2 ? h('span.tl__lab', null, actZh(b.activity, acts)) : null));
    }
  });
  return h(
    'div.tl',
    null,
    h('div.tl__scale', null, [0, 3, 6, 9, 12, 15, 18, 21, 24].map((x) =>
      h('span.tl__tick.t-num', {
        style: `left:${(x / 24) * 100}%`,
        dataset: { edge: x === 0 ? 'start' : x === 24 ? 'end' : '' },
      }, String(x).padStart(2, '0')))),
    h('div.tl__track', null, cells, segs),
    h('div.tl__phases', null, SPANS.map((sp) =>
      h('span.tl__phase', { style: `left:${(sp.from / 24) * 100}%` }, sp.label))),
  );
}/** 选中那一段的编辑器：换活动、挪分界、拆开、并入下一段。 */
function editor(s: State): HTMLElement {
  const blocks = working(s);
  const acts = s.schedule.activities;
  const b = blocks[sel];
  if (!b) return h('p.spanel__empty.t-kai', null, '这份作息里没有可改的时段。');
  const n = (sel + 1) % blocks.length;
  const clone = (): ScheduleBlock[] => blocks.map((x) => ({ ...x }));
  const setAct = (id: string): void => {
    const out = clone();
    out[sel].activity = id;
    setDraft(out);
    store.emit();
  };
  const shift = (d: number): void => {
    if (blocks.length < 2) return;
    if (d > 0 && blockLen(b) <= 1) return;
    if (d < 0 && blockLen(blocks[n]) <= 1) return;
    const out = clone();
    out[sel].end = norm(out[sel].end + d);
    out[n].start = norm(out[n].start + d);
    setDraft(out);
    store.emit();
  };
  const split = (): void => {
    if (blockLen(b) < 2) return;
    const out = clone();
    const mid = norm(b.start + Math.floor(blockLen(b) / 2));
    out.splice(sel, 1, { start: b.start, end: mid, activity: b.activity }, { start: mid, end: b.end, activity: b.activity });
    setDraft(out);
    store.emit();
  };
  const merge = (): void => {
    if (blocks.length <= 1) return;
    const out = clone();
    out[sel].end = out[n].end;
    if (n < sel) { out.splice(n, 1); out.splice(sel - 1, 1); } else out.splice(n, 1);
    sel = Math.max(0, Math.min(sel, out.length - 1));
    setDraft(out);
    store.emit();
  };
  return h(
    'div.planner__edit',
    null,
    h(
      'div.planner__head',
      null,
      h('span.planner__time.t-num', null, `${hh(b.start)} – ${hh(b.end)}`),
      h('span.planner__len.t-num', null, `${blockLen(b)} 小时`),
      h(
        'span.planner__ops',
        null,
        h('button.sched__op', { type: 'button', title: '这一段缩短一小时，下一段跟着变长', disabled: blocks.length < 2 || blockLen(blocks[n]) <= 1, onClick: () => shift(-1) }, '−1h'),
        h('button.sched__op', { type: 'button', title: '这一段延长一小时，下一段跟着缩短', disabled: blocks.length < 2 || blockLen(b) <= 1, onClick: () => shift(1) }, '+1h'),
        h('button.sched__op', { type: 'button', title: '从中间拆成两段，之后各自再改', disabled: blockLen(b) < 2, onClick: split }, '拆开'),
        h('button.sched__op', { type: 'button', title: '把这一段并入下一段', disabled: blocks.length <= 1, onClick: merge }, '并入下一段'),
      ),
    ),
    h(
      'div.planner__acts',
      null,
      acts.map((a) =>
        h('button.actchip', {
          type: 'button',
          class: a.id === b.activity ? 'is-on' : '',
          style: `--c:${activityColor(a.id, acts)}`,
          title: `把 ${hh(b.start)}–${hh(b.end)} 改成「${a.zh}」`,
          onClick: () => setAct(a.id),
        }, a.zh)),
    ),
  );
}

/** 实时预览：这份作息换来什么——办公 / 睡眠 / 熬夜 / 规律度，以及四时段各能办公几小时。 */
function preview(s: State): HTMLElement {
  const need = Math.max(4, s.schedule.sleep_need || 7.5);
  const cur = statsOf(s.schedule.blocks, need);
  const next = statsOf(working(s), need);
  const delta = (a: number, b: number): Child => {
    const d = a - b;
    if (Math.abs(d) < 0.5) return null;
    return h('span.pv__d', { class: d > 0 ? 'is-up' : 'is-down' }, `${d > 0 ? '+' : '−'}${Math.abs(Math.round(d))}`);
  };
  const stat = (k: string, v: string, d: Child, sub: string, level: Tone): HTMLElement =>
    h('div.pv', { dataset: { tone: level } },
      h('span.pv__k', null, k),
      h('span.pv__v.t-num', null, v, d),
      h('span.pv__sub', null, sub));
  return h(
    'div.planner__pv',
    null,
    h(
      'div.pvrow',
      null,
      stat('办公', `${next.work} 小时/天`, delta(next.work, cur.work), '批文件、下训令都从这里面扣', next.work >= 12 ? 'warn' : next.work >= 6 ? 'ok' : 'bad'),
      stat('睡眠', `${next.sleep} 小时`, delta(next.sleep, cur.sleep), `需要 ${Math.round(need)} 小时`, next.sleep >= need ? 'ok' : next.sleep >= need - 1.5 ? 'warn' : 'bad'),
      stat('熬夜', `${next.night} 小时`, delta(next.night, cur.night), '夜里办公，代价是睡眠债', next.night > 0 ? 'bad' : 'ok'),
      stat('规律度', `${pct(next.regularity)}%`, delta(pct(next.regularity), pct(cur.regularity)), `每段可办公 ${next.perPhase} 小时`, tone(pct(next.regularity))),
    ),
    h(
      'div.pvphase',
      null,
      h('span.pvphase__k', null, '四时段可办公'),
      SPANS.map((sp, i) =>
        h('span.pvphase__i', { class: next.byPhase[i] ? '' : 'is-zero' },
          h('b', null, sp.label),
          h('span.t-num', null, `${next.byPhase[i]} 小时`))),
    ),
  );
}

/** 应用草稿：发 set_schedule，成功后清掉草稿。 */
async function applyDraft(): Promise<void> {
  if (!draft || applying) return;
  applying = true;
  draftSeq++;
  store.emit();
  const blocks = draft.map((b) => ({ ...b }));
  const ok = await store.send({ cmd: 'set_schedule', blocks });
  applying = false;
  if (ok) { draft = null; sel = 0; }
  draftSeq++;
  store.emit();
}

function planner(s: State): HTMLElement {
  const dirty = draft !== null;
  return h(
    'div.planner',
    null,
    h(
      'div.planner__presets',
      null,
      h('span.planner__pk', null, '套用方案'),
      PRESETS.map((p) =>
        h('button.pbtn', {
          type: 'button',
          title: p.hint,
          onClick: () => { sel = 0; setDraft(p.blocks.map((b) => ({ ...b }))); store.emit(); },
        }, p.label)),
      h('button.pbtn', { type: 'button', disabled: !dirty, title: '放弃草稿，回到现在正在执行的作息', onClick: () => { clearDraft(); store.emit(); } }, '还原'),
    ),
    h('div.planner__main', null, h('div.planner__dial', null, dial(s)), preview(s)),
    timeline(s),
    editor(s),
    h(
      'div.planner__apply',
      null,
      h('span.planner__note', null, dirty ? '这是草稿：点「应用这份作息」才会生效。' : '现在显示的是正在执行的作息。点色块或钟盘可以改。'),
      h('button.btn.btn--red', { type: 'button', disabled: !dirty || applying, onClick: () => void applyDraft() }, applying ? '应用中……' : '应用这份作息'),
    ),
  );
}// ---------------------------------------------------------------- 右栏：莫兰的处方与个人习惯
const COPING: [string, string][] = [['paint', '画画'], ['walk', '散步'], ['letter', '写信'], ['talk', '倾诉'], ['nap', '午睡'], ['cold', '冷水浴'], ['work', '埋首工作']];

/** 莫兰此刻会说什么：只根据眼前的数字给一句具体的医嘱。 */
function advice(s: State): string {
  const m = s.mind;
  const ep = m.episode;
  const up = ep === 'mania' || ep === 'hypomania' || ep === 'prodrome_mania';
  const down = ep === 'depression' || ep === 'prodrome_depression' || ep === 'mixed';
  if (m.sleep_debt >= 3 && m.meds.barbiturate === 0) return '你欠了睡眠债。莫兰让你今晚睡前服一剂镇静。';
  if (up && m.meds.amphetamine > 0) return '你在往上走，还在用兴奋剂。莫兰让你停。';
  if (down && m.meds.barbiturate >= 2) return '往下沉的时候用大剂量镇静只会更沉。莫兰让你减量。';
  if (m.sleep_debt >= 1.5) return '睡眠债还没还完。今晚早点熄灯。';
  return '按现在的剂量继续，每周复查一次。';
}

function habitBar(k: string, v: number, word: string, good = false): HTMLElement {
  const p = pct(v);
  const level: Tone = good ? (p >= 70 ? 'ok' : p >= 45 ? 'warn' : 'bad') : (p < 20 ? 'ok' : p < 45 ? 'warn' : 'bad');
  return h(
    'div.hbar',
    { dataset: { tone: level } },
    h('span.hbar__k', null, k),
    h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${Math.max(2, p)}%` })),
    h('span.hbar__v.t-num', null, `${p}%`),
    h('span.hbar__w', null, word),
  );
}

function treatmentCard(treatment: TreatmentDef): HTMLElement {
  const minHours = treatment.min_hours ?? (treatment.all_phase_hours ? 2 : treatment.hours);
  const hours = treatment.all_phase_hours
    ? `本段全部 · 至少 ${minHours} 小时`
    : `${Number.isInteger(treatment.hours) ? treatment.hours : treatment.hours.toFixed(1)} 小时`;
  const cooldown = treatment.cooldown_days > 0
    ? `冷却中 · 还需 ${treatment.cooldown_days} 天`
    : `冷却 ${treatment.cooldown_total_days ?? 0} 天`;
  return h(
    'article.treatment-card',
    { dataset: { available: String(treatment.available) } },
    h('header.treatment-card__head', null,
      h('h3.treatment-card__title', null, treatment.label),
      h('span.treatment-card__count.t-num', null, `累计 ${Math.max(0, Math.round(treatment.count))} 次`)),
    h('p.treatment-card__effect.t-kai', null, treatment.effect_note),
    h('div.treatment-card__meta', null,
      h('span.chip', null, `耗时：${hours}`),
      h('span.chip', { class: treatment.cooldown_days > 0 ? 'stag--warn' : '' }, cooldown),
      windowChip(treatment.window, store.state?.time.phase)),
    h('div.treatment-card__gate', null,
      h('span.treatment-card__gate-k', null, '医学门槛'),
      h('span.treatment-card__gate-v', null, treatment.medical_gate ?? '以后端判定为准')),
    treatment.reason
      ? h('p.treatment-card__reason', null, h('b', null, '暂不可用'), h('span', null, treatment.reason))
      : null,
    h('button.btn.btn--sm.btn--paper.treatment-card__btn', {
      type: 'button',
      disabled: !treatment.available,
      title: treatment.available ? `安排${treatment.label}` : treatment.reason,
      onClick: () => void store.send({ cmd: 'doctor', action: treatment.id }),
    }, treatment.available ? `安排${treatment.label}` : '暂不可用'),
  );
}

function clinic(s: State): HTMLElement {
  const m = s.mind;
  const b = s.body;
  const safe = s.game.safe_mode;
  const hoursLeft = Math.max(0, s.hours_left ?? 0);
  const doses = (drug: 'barbiturate' | 'amphetamine', name: string, labels: string[], note: string): HTMLElement =>
    h(
      'div.habit',
      null,
      h('span.habit__name', null, name),
      h('div.habit__doses', null, [0, 1, 2].map((dose) =>
        h('button.pbtn', {
          type: 'button',
          class: m.meds[drug] === dose ? 'is-on' : '',
          disabled: safe,
          title: safe ? '安全模式已禁用成瘾性用药' : `把${name}改为${labels[dose]}`,
          onClick: () => void store.send({ cmd: 'set_med', drug, dose }),
        }, labels[dose]))),
      h('span.habit__note', null, note),
    );
  const cope: [string, string][] = [...COPING, ['drink', '喝一杯']];
  const copingReason = m.coping_used ? '今天已经用过一次' : hoursLeft < 1 ? '这一段剩余时间不足 1 小时' : '';
  return h(
    'div.clinic',
    null,
    h(
      'section.clinic__section.clinic__section--treatments',
      null,
      h('header.clinic__head', null,
        h('h3', null, '治疗安排'),
        h('span', null, `本段剩余 ${hoursLeft} 小时；每项均按医学门槛、耗时与冷却独立校验`)),
      h('div.treatment-grid', null, treatmentsOf(s).map(treatmentCard)),
    ),
    h(
      'div.clinic__lower',
      null,
      h(
        'section.clinic__section',
        null,
        h('header.clinic__head', null, h('h3', null, '处方药'), h('span', null, safe ? '安全模式已禁用' : '调整剂量')),
        safe ? h('p.clinic__safe.t-kai', null, '安全模式：成瘾性用药与激进治疗均已禁用。') : null,
        h('p.clinic__advice.t-kai', null, advice(s)),
        h(
          'div.clinic__meds',
          null,
          doses('barbiturate', '巴比妥', ['停用', '小剂量', '大剂量'],
            m.meds.barbiturate === 0 ? '没在用。' : m.meds.barbiturate === 1 ? '压住躁狂，代价是睡眠债与认知。' : '白天发钝，夜里照样睡不着。'),
          doses('amphetamine', '苯丙胺', ['停用', '小剂量', '大剂量'],
            m.meds.amphetamine === 0 ? '没在用。' : m.meds.amphetamine === 1 ? '驱散抑郁，代价是激活度与成瘾。' : '手在抖，话变多，睡得更少。'),
        ),
      ),
      h(
        'section.clinic__section',
        null,
        h('header.clinic__head', null, h('h3', null, '身体与习惯'), h('span', null, '莫兰持续观察的指标')),
        h(
          'div.clinic__body',
          null,
          habitBar('雪茄', b.tobacco, b.tobacco < 0.2 ? '一天不到两支。' : b.tobacco < 0.45 ? '半盒上下。医生让你少抽。' : '一天一盒以上，咳嗽开始影响睡眠。'),
          habitBar('白兰地', b.alcohol, b.alcohol < 0.15 ? '只在睡前喝一小杯。' : b.alcohol < 0.4 ? '睡前两杯。' : '白兰地已经成了入睡的前提。'),
          habitBar('心脏', b.heart, b.heart >= 0.75 ? '心跳还稳。' : b.heart >= 0.5 ? '爬楼梯会喘。' : '莫兰让你少走动。', true),
          habitBar('肝脏', b.liver, b.liver >= 0.75 ? '指标正常。' : b.liver >= 0.5 ? '指标开始发黄。' : '莫兰在催你戒酒。', true),
        ),
      ),
    ),
    h(
      'section.clinic__section',
      null,
      h('header.clinic__head', null,
        h('h3', null, '个人应对'),
        h('span', null, m.coping_used ? '今天已用过' : `每天一次 · 每次 1 小时 · 本段剩余 ${hoursLeft} 小时`)),
      h('div.clinic__cope', null, cope.map(([kind, label]) => {
        const blocked = safe && kind === 'drink';
        const reason = blocked ? '安全模式已禁用饮酒' : copingReason;
        return h('button.btn.btn--sm.btn--paper', {
          type: 'button',
          disabled: !!reason,
          title: reason || `花 1 小时${label}`,
          onClick: () => void store.send({ cmd: 'coping', kind }),
        }, label);
      })),
    ),
  );
}

// ---------------------------------------------------------------- 书房
function pageBar(title: string, summary: HTMLElement, onBack: () => void): HTMLElement {
  return h(
    'header.study-page__bar',
    null,
    h('button.btn.btn--paper.study-page__back', { type: 'button', onClick: onBack }, '← 返回书房'),
    h('h2.study-page__title', null, title),
    summary,
  );
}

export function StudyRoom(): Component {
  const chart = MoodChart();
  const overviewSlot = h('div.study-home__overview');
  const cardsSlot = h('div.study-home__cards-slot');
  const warnSlot = h('div.study__warn');
  const compassSlot = h('div.compasswrap');
  const plannerSlot = h('div.study__planner');
  const clinicSlot = h('div.study__clinic');
  const moodSummary = h('span.study-page__summary');
  const scheduleSummary = h('span.study-page__summary');
  const clinicSummary = h('span.study-page__summary');
  const meaningSummary = h('span.study-page__summary');

  const home = h('section.study-home', null, overviewSlot, cardsSlot);
  const mood = h(
    'section.study-page',
    { hidden: true },
    pageBar('情绪档案 · 近 90 天', moodSummary, () => setView('home')),
    h('div.study-page__content', null,
      panel('情绪波形与临床阶段', 'quill', '移动鼠标查看每日效价、激活度与状态', 'spanel--mood', chart.el, warnSlot)),
  );
  const schedule = h(
    'section.study-page',
    { hidden: true },
    pageBar('今日作息 · 24 小时', scheduleSummary, () => setView('home')),
    h('div.study-page__content', null,
      panel('钟盘 · 时间轴 · 三套方案', 'clock', '先预览，再应用', 'spanel--planner', plannerSlot)),
  );
  const clinicPage = h(
    'section.study-page',
    { hidden: true },
    pageBar('莫兰诊室与习惯', clinicSummary, () => setView('home')),
    h('div.study-page__content', null, clinicSlot),
  );
  const meaning = h(
    'section.study-page',
    { hidden: true },
    pageBar('精神支柱 · 六维意义罗盘', meaningSummary, () => setView('home')),
    h('div.study-page__content', null,
      panel('意义来源与当前支点', 'study', '六维数值越高，越能缓冲压力与心境波动', 'spanel--compass', compassSlot)),
  );
  const pages: Record<StudyView, HTMLElement> = { home, mood, schedule, clinic: clinicPage, meaning };
  const el = h('div.study.study--no10', { dataset: { view: 'home' } }, home, mood, schedule, clinicPage, meaning);
  let view: StudyView = 'home';

  function setView(next: StudyView): void {
    if (view === next) return;
    view = next;
    for (const [key, page] of Object.entries(pages) as [StudyView, HTMLElement][]) page.hidden = key !== next;
    el.dataset.view = next;
    pages[next].scrollTop = 0;
    store.emit();
  }

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      syncDraft(s);
      const m = s.mind;
      const need = Math.max(4, s.schedule.sleep_need || 7.5);
      const scheduleStatsNow = statsOf(s.schedule.blocks, need);
      const treatments = treatmentsOf(s);
      const meanings = MEANING_KEYS.map((key) => ({ key, value: clamp01(m.meaning_sources[key] ?? 0) })).sort((a, b) => b.value - a.value);
      const average = meanings.reduce((sum, item) => sum + item.value, 0) / meanings.length;
      memo(overviewSlot, `${s.rev}`, () => overview(s));
      memo(cardsSlot, `${s.rev}`, () => homeCards(s, setView));
      memo(warnSlot, `${s.rev}`, () => warnRow(s));
      const extra = meaningExtra(m);
      memo(compassSlot, `${s.rev}`, () => [compass(m.meaning_sources, extra), meaningRead(m.meaning_sources, extra)]);
      memo(plannerSlot, `${s.rev}|${draftSeq}|${sel}`, () => planner(s));
      memo(clinicSlot, `${s.rev}`, () => clinic(s));
      memo(moodSummary, `${s.rev}`, () => `${m.episode_zh || EP_ZH[m.episode] || m.episode} · 严重度 ${pct(m.severity)}% · 先兆 ${m.warning_signs?.length ?? 0} 项`);
      memo(scheduleSummary, `${s.rev}`, () => `办公 ${scheduleStatsNow.work} 小时 · 睡眠 ${scheduleStatsNow.sleep} 小时 · 规律度 ${pct(scheduleStatsNow.regularity)}% · 本段剩余 ${Math.max(0, s.hours_left ?? 0)} 小时`);
      memo(clinicSummary, `${s.rev}`, () => `可用治疗 ${treatments.filter((treatment) => treatment.available).length} / ${treatments.length} · 本段剩余 ${Math.max(0, s.hours_left ?? 0)} 小时 · 个人应对${m.coping_used ? '今天已用' : '今天可用'}`);
      memo(meaningSummary, `${s.rev}`, () => `最强支点「${MEANING_ZH[meanings[0].key]}」${pct(meanings[0].value)}% · 六维均值 ${pct(average)}%`);
      chart.update();
    },
  };
}
