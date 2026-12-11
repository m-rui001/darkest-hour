// 人物肖像卡：纸质相框 + 照片 + 手写名牌。缺图时用一张"剪影肖像"（按人物特征画）代替。
import type { SceneCast } from '../types';
import { h } from '../dom';

export interface PortraitCard {
  el: HTMLElement;
  id: string;
  setSpeaking(on: boolean): void;
  setDimmed(on: boolean): void;
}

/** 剪影特征：没照片的人按这些特征画一身剪影，而不是千篇一律的占位头像。 */
interface Traits {
  glasses?: boolean;     // 眼镜（在剪影上用留白表现）
  moustache?: boolean;   // 小胡子
  cap?: boolean;         // 军帽 / 大檐帽
  uniform?: boolean;     // 军装：肩章 + 排扣，不画西装领口
  longHair?: boolean;    // 长发
  tie?: boolean;         // 领带（西装领口里那条）
}

const TRAITS: Record<string, Traits> = {
  colville: { uniform: true, tie: false },
  cunningham: { uniform: true, cap: true },
  dalton: { glasses: true, tie: true },
  dowding: { uniform: true },
  ismay: { uniform: true },
  lindemann: { glasses: true, tie: true },
  marigold: { longHair: true },
  martin: { tie: true },
  moran: { glasses: true, tie: true },
  reith: { tie: true },
  thompson: { tie: true },
  landemare: { longHair: true },
  // 后来补写的回响里新出场的人（没有照片，按特征画）
  akers: { glasses: true, tie: true },
  badoglio: { uniform: true, cap: true, moustache: true },
  cadogan: { glasses: true, tie: true },
  frisch: { glasses: true, tie: true },
  gandhi: { glasses: true },
  harriman: { tie: true },
  mikolajczyk: { tie: true, moustache: true },
  peierls: { glasses: true, tie: true },
  percival: { uniform: true, cap: true },
  pim: { tie: true },
  tedder: { uniform: true, cap: true },
  wingate: { uniform: true, cap: true, moustache: true },
  // 补进人物表的四个历史人物
  reynaud: { tie: true },
  petain: { uniform: true, cap: true, moustache: true },
  weygand: { uniform: true, cap: true },
  winant: { glasses: true, tie: true },
};

/** 剪影：侧面胸像（1940 年代报刊剪影的路子）+ 特征部件。viewBox 100×120，面朝左。 */
function silhouetteSvg(id: string, side: string): string {
  const t = TRAITS[id] ?? {};
  const parts: string[] = [];
  // 头颈肩：额 → 鼻 → 唇 → 下巴 → 前颈 → 肩 → 后颈 → 后脑
  parts.push(
    '<path d="M10 120c1-16 10-26 24-29 3-3 3-7 1-11-5-1-9-3-10-7-1-3 1-5 0-8-1-2 1-4 0-6-3-1-7-3-8-6 3-4 7-10 9-16 1-6 4-12 10-16 8-6 22-6 30 0 8 6 10 18 6 28-2 8-6 14-8 20-2 8 0 16 4 20 12 4 21 14 22 31z"/>',
  );
  if (t.longHair) {
    // 长发：后脑到肩背的一团
    parts.push('<path d="M62 20c10 6 14 20 12 34-1 8-3 16-2 24 1 8 5 14 9 18l-22 0c-4-10-4-22-2-32 2-10 4-18 2-26z"/>');
  }
  if (t.cap) {
    // 大檐帽：帽顶 + 帽檐（朝前伸出）
    parts.push('<path d="M30 24c3-10 14-15 28-14s22 7 23 17l-2 4H32z"/>');
    parts.push('<path d="M14 30h22c1 3-1 5-5 5H19c-3 0-5-2-5-5z"/>');
  }
  if (t.moustache) parts.push('<path d="M24 62c3-2 7-2 9 1-3 1-6 1-9-1z"/>');
  if (t.glasses) {
    parts.push('<g fill="none" stroke-width="2" class="cut"><circle cx="33" cy="40" r="5.2"/><path d="M38 40h14"/></g>');
  }
  if (t.uniform) {
    // 肩章 + 领口
    parts.push('<path class="cut" d="M52 96l16 3-2 5-16-3z"/>');
    parts.push('<path class="cut" d="M36 90l8 10-5 3-8-10z"/>');
  } else {
    // 衬衫领 + 领带
    parts.push('<path class="cut" d="M36 88l9 12-6 4-8-12z"/>');
    if (t.tie) parts.push('<path d="M40 100l5 3-3 17-6-2z"/>');
  }
  // 站在左边的人朝右看：永远面朝画面中央
  const flip = side === 'left' ? ' transform="translate(100 0) scale(-1 1)"' : '';
  return `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 120" preserveAspectRatio="xMidYMax meet"><g class="bust"${flip}>${parts.join('')}</g></svg>`;
}

const CLIP = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 48" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round"><path d="M8 44V10.5c0-3.6 2-5.6 4.6-5.6s4.4 2 4.4 5.4v27.4c0 2.9-1.6 4.6-3.9 4.6-2.2 0-3.7-1.6-3.7-4.3V13.2c0-1.4.8-2.3 2-2.3s2 .9 2 2.3v22.6"/></svg>`;

export function PortraitCard(cast: SceneCast, index: number): PortraitCard {
  const img = h('img', { class: 'pcard__img', alt: cast.name, decoding: 'async' });
  const initial = (cast.name || '？').trim().charAt(0);
  const el = h(
    'figure.pcard',
    { dataset: { side: cast.side, id: cast.id }, style: `--i:${index}` },
    h('span.pcard__clip', { html: CLIP, 'aria-hidden': 'true' }),
    h(
      'div.pcard__photo',
      null,
      h(
        'div.pcard__fallback',
        { 'aria-hidden': 'true' },
        h('span.pcard__bust', { html: silhouetteSvg(cast.id, cast.side) }),
        h('span.pcard__initial', null, initial),
      ),
      img,
      h('span.pcard__gloss'),
    ),
    h('figcaption.pcard__name', null, h('span.t-kai', null, cast.name), h('span.pcard__role.t-type', null, cast.id)),
  );

  img.addEventListener('load', () => el.classList.add('has-img'));
  img.addEventListener('error', () => {
    el.classList.remove('has-img');
    img.removeAttribute('src');
  });
  if (cast.portrait) img.src = `/assets/portraits/${encodeURIComponent(cast.portrait)}.jpg`;

  return {
    el,
    id: cast.id,
    setSpeaking(on: boolean) {
      el.classList.toggle('is-speaking', on);
    },
    setDimmed(on: boolean) {
      el.classList.toggle('is-dim', on);
    },
  };
}

/** 场景标题牌（场景名 · 地点 · 日期）。 */
export function ScenePlate(title: string, place: string, date: string, level: string): HTMLElement {
  // 后端的 title 已是"地点 · 时辰"：地点若已含在标题里，副行只写日期，不重复。
  const sub = place && !title.includes(place) ? `${place} · ${date}` : date;
  return h(
    'div.scene__plate',
    null,
    h('span.scene__level.t-type', null, `${level} 级`),
    h('div.scene__plate-text', null, h('span.scene__title.t-display', null, title), h('span.scene__place.t-kai', null, sub)),
  );
}

/** 背景兜底提示（仅在缺图时可见，角落小字，不抢画面）。 */
export function fallbackNote(cg: string): HTMLElement {
  return h('div.bd__note.t-type', null, `示意背景 · ${cg}`);
}
