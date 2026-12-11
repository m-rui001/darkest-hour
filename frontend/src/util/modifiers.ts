// 衰减修正（decaying modifier）的共用读法：按 stat 汇总、给出中文名与"还剩几天"。
// 顶栏大数与内阁室的柱子都用它，保证两处口径一致。
import type { Modifier, State } from '../types';
import { fmtSigned } from './format';

/** stat 名 → 中文（顶栏与内阁室之外也能用） */
export const STAT_ZH: Record<string, string> = {
  national_will: '国家意志',
  political_capital: '政权资本',
  war_support: '战争支持',
  cabinet_unity: '内阁团结',
  commons: '下院支持',
  press: '媒体',
  public: '公众',
  crown: '国王信任',
  generals: '将领信任',
  whitehall: '白厅信任',
  opposition_threat: '反对派威胁',
  tonnage: '吨位',
  imperial_integrity: '帝国完整',
  postwar_vision: '战后构想',
  usa: '美国关系',
  ussr: '苏联关系',
  dominions: '自治领',
  free_france: '自由法国',
  india: '印度',
  intelligence: '情报',
  radar: '雷达',
  air_defense: '防空',
  deception: '欺骗',
  soe: '特别行动处',
};

export function modsOf(s: State | null | undefined, key: string): Modifier[] {
  return (s?.modifiers ?? []).filter((m) => m.key === key);
}

export function modNet(list: Modifier[]): number {
  return list.reduce((n, m) => n + m.value, 0);
}

/** 悬停提示里的逐条说明 */
export function modLines(list: Modifier[]): string[] {
  return list.map((m) => `· ${m.source || '未署名'} ${fmtSigned(m.value)}（还剩 ${m.days_left} 天）`);
}

/** 签名：变了才重绘 */
export function modSig(list: Modifier[]): string {
  return list.map((m) => `${m.source}:${m.value}:${m.days_left}`).join(',');
}

/** 修正牌（▲3 / ▼2）：没有生效修正时返回 null */
export function modChip(list: Modifier[], cls = 'stat__mod'): HTMLElement | null {
  const net = modNet(list);
  if (Math.abs(net) < 0.05) return null;
  const el = document.createElement('span');
  el.className = `${cls} ${net > 0 ? 'is-up' : 'is-down'}`;
  el.textContent = `${net > 0 ? '▲' : '▼'}${Math.abs(Math.round(net * 10) / 10)}`;
  return el;
}
