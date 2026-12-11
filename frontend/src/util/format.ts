// 格式化与派生量：日期、阶段、数值语义色。
import type { Phase, State, Episode, Tone } from '../types';

export const PHASES: Phase[] = ['morning', 'day', 'evening', 'night'];

export const PHASE_ZH: Record<Phase, string> = {
  morning: '晨',
  day: '午后',
  evening: '暮',
  night: '夜',
};

/** 四段的钟点与当日进度（契约 2.3）：晨 08:00 · 昼 13:00 · 暮 19:00 · 夜 23:30 */
export const PHASE_HOUR: Record<Phase, number> = { morning: 8, day: 13, evening: 19, night: 23.5 };
export const PHASE_TIME: Record<Phase, string> = { morning: '08:00', day: '13:00', evening: '19:00', night: '23:30' };
/** 单字标签：进度点与简报条上用 */
export const PHASE_SHORT: Record<Phase, string> = { morning: '晨', day: '昼', evening: '暮', night: '夜' };

export const PHASE_LONG: Record<Phase, string> = {
  morning: '清晨',
  day: '午后',
  evening: '傍晚',
  night: '深夜',
};

const WEEKDAYS = ['星期日', '星期一', '星期二', '星期三', '星期四', '星期五', '星期六'];
const MONTHS_ZH = ['一月', '二月', '三月', '四月', '五月', '六月', '七月', '八月', '九月', '十月', '十一月', '十二月'];
const MONTHS_EN = ['JAN', 'FEB', 'MAR', 'APR', 'MAY', 'JUN', 'JUL', 'AUG', 'SEP', 'OCT', 'NOV', 'DEC'];

export interface DateParts {
  year: number; month: number; day: number;
  monthZh: string; monthEn: string;
  weekday: string;
  iso: string;
}

export function parseDate(iso: string): DateParts {
  const m = /^(\d{4})-(\d{2})-(\d{2})$/.exec(iso);
  const year = m ? Number(m[1]) : 1940;
  const month = m ? Number(m[2]) : 5;
  const day = m ? Number(m[3]) : 10;
  const wd = new Date(Date.UTC(year, month - 1, day)).getUTCDay();
  return { year, month, day, monthZh: MONTHS_ZH[month - 1] ?? '', monthEn: MONTHS_EN[month - 1] ?? '', weekday: WEEKDAYS[wd] ?? '', iso };
}

export function addDays(iso: string, days: number): string {
  const p = parseDate(iso);
  const d = new Date(Date.UTC(p.year, p.month - 1, p.day + days));
  return d.toISOString().slice(0, 10);
}

export function nextPhase(phase: Phase): Phase {
  const i = PHASES.indexOf(phase);
  return PHASES[(i + 1) % PHASES.length] ?? 'morning';
}

export type Level = 'ok' | 'warn' | 'bad' | 'mute';

/** 0–100 量表 → 语义等级。 */
export function levelOf(v: number, warnBelow = 40, okAbove = 60): Level {
  if (v < warnBelow) return 'bad';
  if (v >= okAbove) return 'ok';
  return 'warn';
}

export function episodeLevel(ep: Episode): Level {
  switch (ep) {
    case 'euthymia':
    case 'recovery':
      return 'ok';
    case 'hypomania':
      return 'warn';
    case 'prodrome_mania':
    case 'prodrome_depression':
      return 'warn';
    default:
      return 'bad';
  }
}

export type Lens = 'euthymia' | 'mania' | 'depressive' | 'mixed' | 'psychotic';

export function lensOf(ep: Episode): Lens {
  switch (ep) {
    case 'hypomania':
    case 'mania':
    case 'prodrome_mania':
      return 'mania';
    case 'depression':
    case 'prodrome_depression':
      return 'depressive';
    case 'mixed':
    case 'psychotic':
      return 'mixed';
    default:
      return 'euthymia';
  }
}

export function fmtSigned(v: number, digits = 2): string {
  return (v >= 0 ? '+' : '−') + Math.abs(v).toFixed(digits);
}

export function fmtInt(v: number): string {
  return Math.round(v).toLocaleString('en-US');
}

/** 家庭：配偶与子女的信任/亲密均值（0–100）。 */
export function familyIndex(s: State): number {
  const kin = s.people.filter((p) => p.alive && /妻|女|子|父|母/.test(p.role));
  if (!kin.length) return 0;
  const sum = kin.reduce((acc, p) => acc + (p.trust + p.intimacy) / 2, 0);
  return Math.round(sum / kin.length);
}

export const TONE_ZH: Record<Tone, string> = {
  normal: '寻常',
  manic: '躁狂',
  depressive: '抑郁',
  mixed: '混合',
};

export const KIND_ZH: Record<string, string> = {
  cable: '电报',
  memo: '备忘录',
  press: '新闻',
  letter: '信件',
  report: '报告',
  bulletin: '公报',
  family: '家书',
  doctor: '医嘱',
  intel: '情报',
  war: '战报',
  politics: '政情',
  military: '军情',
  diplomatic: '外交',
  personal: '私函',
  medical: '医嘱',
};

/** 红盒子类别中文名；未知类别统一显示「文件」，绝不把英文 key 露给玩家。 */
export function kindZh(kind: string): string {
  return KIND_ZH[kind] ?? '文件';
}

export const POSTURE_ZH: Record<string, string> = {
  defend: '防御',
  counter: '局部反击',
  attack: '攻势',
  all_out: '全面攻势',
  hold: '死守',
  retreat: '撤退',
};
