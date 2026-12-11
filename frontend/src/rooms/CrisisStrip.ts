// 地图室顶部的指挥条：左边是战时危机倒计时牌，右边是「战况与今日要务」——
// 昨日伤亡、正在激战地点数、最新失守 / 光复红标（点一下地图飞过去定位），以及战报与生死簿的入口。
// 两者并排放在同一条里，不额外多占一行把地图压扁。
import type { Crisis, State } from '../types';
import type { Component, RoomId } from '../store';
import { memo, normalizeMapTab, store } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { URGENCY_ZH, bulletinOf, crisesOf, crisisPct, directiveOf, recentTerritoryChanges } from '../util/v2';

const ROOM_ALIASES: Record<string, RoomId> = {
  map: 'map', war: 'map', map_room: 'map',
  focus: 'focus', cabinet: 'cabinet', study: 'study', chartwell: 'chartwell', diary: 'diary',
};

/** 抽屉名归一：旧标签名（战区 / 调防 / 生产 / 科研 / 海空 / 情报 / 外交 / 亲决 / 竞选）全部落到 6 个新标签。 */
const DEFAULT_TAB = '战局与调防';
/** 地图区窄到这条宽度以下，危机条就折成两行（契约 24 B7）。 */
const NARROW_WIDTH = 1160;

function roomOf(c: Crisis): RoomId {
  return ROOM_ALIASES[c.room_hint ?? 'map'] ?? 'map';
}

function tabOf(c: Crisis): string {
  return normalizeMapTab(c.tab_hint) ?? DEFAULT_TAB;
}

function trendText(trend: number): string {
  if (trend > 0) return `▲ +${trend}`;
  if (trend < 0) return `▼ −${Math.abs(trend)}`;
  return '— 0';
}

function jumpLabel(c: Crisis): string {
  const tab = tabOf(c);
  if (roomOf(c) !== 'map') return '前往处理';
  return `直达${tab}`;
}

/** 战况与今日要务：一眼看完昨天死了多少人、哪里在打、哪里刚丢。 */
function warBrief(s: State): HTMLElement {
  const b = bulletinOf(s);
  const changes = recentTerritoryChanges(s);
  const latest = [...changes].sort((x, y) => (y.day ?? 0) - (x.day ?? 0))[0] ?? null;
  const d = directiveOf(s);
  const battles = b?.active_battles.length ?? 0;
  return h(
    'div.warbrief',
    { dataset: { alert: String(store.ui.bulletinAlert) } },
    h(
      'div.warbrief__stats',
      null,
      h('span.warbrief__stat', { title: '昨日英军与盟军阵亡' },
        h('span.warbrief__k', null, '昨日阵亡'),
        h('b.t-num', { class: (b?.casualties_today ?? 0) >= 700 ? 'is-bad' : '' }, String(b?.casualties_today ?? 0))),
      h('span.warbrief__stat', { title: '昨日平民伤亡' },
        h('span.warbrief__k', null, '平民'),
        h('b.t-num', { class: (b?.civilian_today ?? 0) >= 60 ? 'is-bad' : '' }, String(b?.civilian_today ?? 0))),
      h('span.warbrief__stat', { title: '正在激战的地点' },
        h('span.warbrief__k', null, '激战'),
        h('b.t-num', null, `${battles} 处`)),
    ),
    h(
      'div.warbrief__acts',
      null,
      latest
        ? h(
            'button.warbrief__tag',
            {
              type: 'button',
              dataset: { fell: String(latest.fell) },
              title: `${latest.summary || latest.region_name}——点一下让地图飞过去定位`,
              onClick: () => store.focusRegion(latest.region_id),
            },
            h('span.warbrief__flag', null, latest.fell ? '失守' : '光复'),
            h('span.warbrief__place', null, latest.region_name),
            h('span.warbrief__go', { 'aria-hidden': 'true' }, icon('pin')),
          )
        : h('span.warbrief__calm', null, '近三天无易手'),
      h(
        'button.btn.btn--sm.btn--paper.warbrief__btn',
        { type: 'button', title: '打开白厅每日战报：伤亡电报、失守警报与激战前线', onClick: () => store.openBulletin('report') },
        icon('bulletin'),
        '今日战报',
      ),
      h(
        'button.btn.btn--sm.btn--red.warbrief__btn',
        {
          type: 'button',
          title: d ? `${d.title}——三步直达` : '眼下头等大事',
          onClick: () => store.openBulletin('directive'),
        },
        icon('warning'),
        '生死簿',
      ),
    ),
  );
}

export function CrisisStrip(): Component {
  const el = h('section.crisis-strip', { 'aria-label': '战时危机倒计时与战况要务' });
  let collapsed = false;
  let pinnedId: string | null = null;

  function jump(c: Crisis): void {
    pinnedId = null;
    const room = roomOf(c);
    if (room === 'map') store.go('map', { mapTab: tabOf(c) });
    else store.go(room);
  }

  function card(c: Crisis, index: number): HTMLElement {
    const pinned = pinnedId === c.id;
    const pct = crisisPct(c);
    return h(
      'article.crisis-card',
      {
        dataset: { urgency: c.urgency, index: String(index + 1), id: c.id },
        class: pinned ? 'is-pinned' : undefined,
        onPointerleave: () => {
          if (pinnedId !== c.id) return;
          pinnedId = null;
          render();
        },
      },
      h(
        'button.crisis-card__pin',
        {
          type: 'button',
          'aria-expanded': String(pinned),
          title: pinned ? '收起危机研判' : '展开危机研判',
          onClick: () => { pinnedId = pinned ? null : c.id; render(); },
        },
        h('span.crisis-card__urgency', null, URGENCY_ZH[c.urgency]),
        h('span.crisis-card__title', null, c.title),
        h('span.crisis-card__days.t-num', null, `剩 ${c.days_left} 天`),
        h('span.crisis-card__trend.t-num', { dataset: { trend: c.trend > 0 ? 'up' : c.trend < 0 ? 'down' : 'flat' } }, trendText(c.trend)),
        h('span.crisis-card__bar', null, h('i', { style: `width:${pct}%` })),
        h('span.crisis-card__score.t-num', null, `${Math.round(c.progress)} / ${Math.round(c.target)}`),
      ),
      h(
        'div.crisis-card__detail',
        { role: 'dialog', 'aria-label': `${c.title}危机研判` },
        h('div.crisis-card__detail-head', null,
          h('span.crisis-card__detail-kicker', null, `${URGENCY_ZH[c.urgency]} · 还剩 ${c.days_left} 天`),
          h('strong', null, c.title)),
        h('p.crisis-card__summary.t-kai', null, c.summary || '后端尚未给出这条危机的研判。'),
        h('p.crisis-card__stakes', null, c.stakes || '失守后果尚未送达。'),
        h('div.crisis-card__detail-foot', null,
          h('span.crisis-card__detail-score.t-num', null, `进度 ${Math.round(c.progress)} / ${Math.round(c.target)} · 本段 ${trendText(c.trend)}`),
          h('button.btn.btn--sm.btn--red', { type: 'button', onClick: () => jump(c) }, jumpLabel(c), h('span.btn__icon', null, icon('arrow')))),
      ),
    );
  }

  function render(): void {
    const s = store.state;
    if (!s) { el.hidden = true; return; }
    const crises = crisesOf(s);
    // 没有危机时也要留着：右边那张「战况与今日要务」牌是每天早上的第一眼
    el.hidden = false;
    if (pinnedId && !crises.some((c) => c.id === pinnedId)) pinnedId = null;
    const top = crises[0];
    el.classList.toggle('is-collapsed', collapsed);
    el.dataset.count = String(crises.length);
    memo(el, `${s.rev}|${collapsed}|${pinnedId}|${store.ui.bulletinAlert}|${crises.map((c) => `${c.id}:${c.progress}:${c.days_left}:${c.trend}:${c.urgency}`).join('|')}`, () => [
      h(
        'button.crisis-strip__toggle',
        {
          type: 'button',
          'aria-expanded': String(!collapsed),
          title: collapsed ? '展开战时危机牌' : '收起战时危机牌',
          onClick: () => { collapsed = !collapsed; pinnedId = null; render(); },
        },
        h('span.crisis-strip__icon', null, icon('warning')),
        h('span.crisis-strip__label', null, '战时危机'),
        h('span.crisis-strip__count.t-num', null, String(crises.length)),
        collapsed && top ? h('span.crisis-strip__summary', null, `${top.title} · 剩 ${top.days_left} 天`) : null,
        h('span.crisis-strip__chevron', null, collapsed ? '展开' : '收起'),
      ),
      h('div.crisis-strip__cards', null, crises.map(card)),
      warBrief(s),
    ]);
    syncNarrow();
  }

  // 地图区变窄（红盒子展开、抽屉拉开、窗口缩小）时折成两行：开关 + 战况牌一行，危机卡一行。
  const syncNarrow = (): void => {
    const w = el.getBoundingClientRect().width;
    if (w < 1) return;
    el.dataset.narrow = w < NARROW_WIDTH ? 'true' : 'false';
  };
  if (typeof ResizeObserver !== 'undefined') new ResizeObserver(syncNarrow).observe(el);
  window.addEventListener('resize', syncNarrow);
  syncNarrow();

  // 点开后的危机详情只是临时浮层：点卡片 / 详情以外任何位置，或按 Esc，都立刻收起。
  document.addEventListener('pointerdown', (ev) => {
    const closing = pinnedId;
    if (!closing) return;
    const target = ev.target instanceof Element ? ev.target : null;
    const card = target?.closest<HTMLElement>('.crisis-card') ?? null;
    if (card?.dataset.id === closing && el.contains(card)) return;
    window.setTimeout(() => {
      if (pinnedId !== closing) return;
      pinnedId = null;
      render();
    }, 0);
  }, true);
  document.addEventListener('keydown', (ev) => {
    if (ev.key !== 'Escape' || !pinnedId) return;
    pinnedId = null;
    render();
  });

  return { el, update: render };
}