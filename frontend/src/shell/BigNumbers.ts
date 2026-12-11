// 每个数都有单位、语义色与一条量条；有衰减修正生效时，数字旁边出一枚"▲/▼ 净量"小牌，
// 鼠标悬停能看到每一笔修正的来源与剩余天数（借鉴 Vic3 的 decaying modifier 提示）。
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { levelOf, type Level } from '../util/format';
import { modChip, modLines, modNet, modSig, modsOf } from '../util/modifiers';

interface StatDef {
  key: string;
  label: string;
  value: string;
  unit: string;
  sub: string;
  level: Level;
  meter: number | null;
  title: string;
  statKey?: string;   // 对应后端的 stat 名（用于汇总衰减修正）
}

const STAT_KEY_OF: Record<string, string> = {
  will: 'national_will',
  capital: 'political_capital',
  tonnage: 'tonnage',
};

/** 某个大数当前生效的修正：净量 + 逐条说明（给 title 用） */
function modsFor(d: StatDef): { net: number; lines: string[]; sig: string; chip: HTMLElement | null } {
  const mine = d.statKey ? modsOf(store.state, d.statKey) : [];
  return { net: modNet(mine), lines: modLines(mine), sig: modSig(mine), chip: modChip(mine) };
}

function defs(): StatDef[] {
  const s = store.state!;
  const hd = s.headline;
  const tonnage = hd.tonnage;
  const tonnageLevel: Level = tonnage < 12 ? 'bad' : tonnage >= 18 ? 'ok' : 'warn';
  return [
    {
      key: 'will', label: '国家意志', value: String(Math.round(hd.national_will)), unit: '/100',
      sub: '抵抗到底的共识', level: levelOf(hd.national_will), meter: hd.national_will,
      title: '国家意志：政府与公众在多大程度上愿意把战争打下去', statKey: STAT_KEY_OF.will,
    },
    {
      key: 'capital', label: '政权资本', value: String(Math.round(hd.political_capital)), unit: '/100',
      sub: '可用于说服与交易的政治额度', level: levelOf(hd.political_capital), meter: hd.political_capital,
      title: '政权资本：能花在人事、议案与干预上的政治筹码', statKey: STAT_KEY_OF.capital,
    },
    {
      key: 'tonnage', label: '吨位', value: tonnage.toFixed(1), unit: '百万吨',
      sub: `本周损失 ${s.war.naval.sinkings_week.toFixed(2)} · 潜艇 ${s.war.naval.u_boats}`,
      level: tonnageLevel, meter: Math.min(100, (tonnage / 25) * 100),
      title: '商船吨位：大西洋海战的命脉', statKey: STAT_KEY_OF.tonnage,
    },
  ];
}

export function BigNumbers(): Component {
  const el = h('div.stats', { role: 'group', 'aria-label': '国家概览' });

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const list = defs();
      const mods = list.map((d) => modsFor(d));
      memo(el, `${list.map((d, i) => `${d.key}:${d.value}:${d.sub}:${d.level}:${d.meter}:${mods[i].sig}`).join('|')}`, () =>
        list.map((d, i) => {
          const m = mods[i];
          const tip = m.lines.length ? `${d.title}\n\n正在生效的修正：\n${m.lines.join('\n')}` : d.title;
          return h(
            'div.stat',
            {
              dataset: { level: d.level },
              title: tip,
            },
            h('div.stat__label.t-label', null, d.label, d.unit.length > 3 ? h('span.stat__unit', null, d.unit) : null),
            h(
              'div.stat__value',
              null,
              h('span.stat__num.t-num', null, d.value),
              d.unit && d.unit.length <= 3 ? h('span.stat__unit', null, d.unit) : null,
              m.chip,
            ),
            d.meter !== null ? h('div.meter', { class: `meter--${d.level}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, d.meter))}%` })) : null,
            h('div.stat__sub.t-clamp-1', null, d.sub),
          );
        }),
      );
    },
  };
}
