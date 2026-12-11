// 国策房间：分支的骨架。互斥组里选一个国策，就等于选了一条分支。
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { focusGateOf, windowChip } from '../util/v2';

interface FocusItem {
  id: string;
  name: string;
  desc: string;
  branch: string;
  tier: number;
  days: number;
  state: number; // 0 锁定 1 可选 2 进行中 3 已完成
  progress: number;
  excl?: string[];
  /** 只能在这些时段开始；旧后端没有这个字段。 */
  window?: string;
  /** 现在能不能开始；旧后端没有这个字段（只看 state）。 */
  available?: boolean;
  /** 不能开始的原因（后端可选）。 */
  reason?: string;
}

const BRANCH_ZH: Record<string, string> = {
  BR01: '主线', BR02: '和平试探', BR03: '大西洋', BR04: '地中海', BR05: '轰炸',
  BR06: '帝国', BR07: '苏联', BR08: '太平洋', BR09: '科技', BR10: '社会', BR13: '退居幕后',
  BR14: '南翼战略',   // 地中海 / 巴尔干那条线（"欧洲柔软的下腹部"）
};

const TIER_ZH = ['一九四〇 · 五月', '一九四〇 · 夏', '一九四一 · 战略重心', '一九四一 · 下半年', '一九四一 · 十二月'];

function card(f: FocusItem): HTMLElement {
  const stateZh = ['未解锁', '可选', '进行中', '已完成'][f.state] ?? '';
  const phase = store.state?.time.phase;
  const gate = focusGateOf(f);
  // 后端说不行就原样亮出后端的理由（含「现在不是时候」）；后端没表态才只看 state。
  const why = f.state === 1 && !gate.available ? (gate.reason || '现在不能开始') : '';
  const btn =
    f.state === 1
      ? h('button.btn.btn--sm.focus__go', {
        type: 'button',
        disabled: !!why,
        title: why || `开始「${f.name}」（${f.days} 天）`,
        onClick: () => void store.send({ cmd: 'start_focus', id: f.id }),
      }, why ? '暂不可用' : '开始')
      : null;
  const bar =
    f.state === 2
      ? h('div.focus__bar', null, h('span.focus__fill', { style: `width:${Math.min(100, Math.round((f.progress / Math.max(1, f.days)) * 100))}%` }))
      : null;
  return h(
    'article.focus',
    { class: `is-${['locked', 'open', 'active', 'done'][f.state] ?? 'locked'}`, 'data-branch': f.branch },
    h('header.focus__head', null, h('h3.focus__name', null, f.name), h('span.focus__branch.t-label', null, BRANCH_ZH[f.branch] ?? f.branch)),
    h('p.focus__desc.t-kai', null, f.desc),
    f.state === 1 ? h('div.focus__chips', null, windowChip(f.window, phase)) : null,
    h('footer.focus__foot', null, h('span.focus__state.t-type', null, f.state === 2 ? `${stateZh} ${f.progress}/${f.days} 天` : stateZh), bar, btn),
    why ? h('p.focus__why.t-kai', null, why) : null,
  );
}

/** 右栏：分支总览。每条分支走到哪一步、还剩几步，一眼看清。 */
function branchPanel(fs: FocusItem[]): HTMLElement {
  const order = Object.keys(BRANCH_ZH);
  const byId = new Map(fs.map((f) => [f.id, f]));
  const rows = order
    .map((id) => ({ id, items: fs.filter((f) => f.branch === id) }))
    .filter((b) => b.items.length > 0)
    .map((b) => {
      const done = b.items.filter((f) => f.state === 3).length;
      const active = b.items.filter((f) => f.state === 2).length;
      const open = b.items.filter((f) => f.state === 1).length;
      // 封死 = 互斥的兄弟国策已经选了；"未到" = 条件还没成熟
      const sealed = b.items.filter((f) => f.state === 0 && (f.excl ?? []).some((e) => { const o = byId.get(e); return !!o && o.state >= 2; })).length;
      const dead = open === 0 && active === 0 && done < b.items.length && sealed >= b.items.length - done;
      const stateZh = active ? '进行中' : open ? '可选' : done === b.items.length ? '走完' : dead ? '已封死' : '未到';
      return h('li.branch', { dataset: { dead: String(dead), active: String(active > 0) } },
        h('span.branch__name', null, BRANCH_ZH[b.id] ?? b.id),
        h('span.branch__state', null, stateZh),
        h('span.branch__bar', null, h('i', { style: `width:${Math.round((done / b.items.length) * 100)}%` })),
        h('span.branch__num.t-num', null, `${done}/${b.items.length}`));
    });
  return h('aside.branches', null,
    h('h3.branches__title', null, '分支'),
    h('ul.branches__list', null, rows));
}

export function FocusRoom(): Component {
  const grid = h('div.focusroom');
  const side = h('div.focusroom__side');
  const el = h('section.focusroom__wrap', null, grid, side);

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const fs = (s.focuses ?? []) as FocusItem[];
      const key = `${s.time.phase}|${fs.map((f) => `${f.id}:${f.state}:${f.progress}:${f.available ?? ''}:${f.window ?? ''}:${f.reason ?? ''}`).join('|')}`;
      memo(side, key, () => branchPanel(fs));
      memo(grid, key, () => {
        const tiers = Array.from(new Set(fs.map((f) => f.tier))).sort((a, b) => a - b);
        return tiers.map((t) =>
          h(
            'div.focusrow',
            null,
            h('h2.focusrow__title.t-display', null, TIER_ZH[t] ?? `第 ${t} 层`),
            h('div.focusrow__cards', null, fs.filter((f) => f.tier === t).map(card)),
          ),
        );
      });
    },
  };
}
