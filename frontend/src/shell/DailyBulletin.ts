// 白厅每日战报与今日要务：昨日伤亡与战损电报 / 失守与易手警报 / 正在激战的前线 / 眼下头等大事。
// 一天一份，早上打开：先看昨天死了多少人、哪里刚丢、哪里正在打，再看今天最要命的那件事怎么办。
import type { ActiveBattle, Bulletin, Directive, State, TerritoryChange } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { URGENCY_ZH, battleIdOf, battleProgressOf, bulletinOf, directiveOf, directivePct, modifierDir, recentTerritoryChanges } from '../util/v2';

function n(v: number): string {
  return Math.round(v).toLocaleString('en-US');
}

function stat(k: string, v: string, note: string, tone: 'bad' | 'warn' | 'mute' = 'mute'): HTMLElement {
  return h(
    'div.wbstat',
    { dataset: { tone } },
    h('span.wbstat__k', null, k),
    h('b.wbstat__v.t-num', null, v),
    h('span.wbstat__n', null, note),
  );
}

function secHead(no: string, title: string, note: string | null): HTMLElement {
  return h(
    'header.wbsec__head',
    null,
    h('span.wbsec__no.t-type', null, no),
    h('h3.wbsec__title', null, title),
    note ? h('span.wbsec__note', null, note) : null,
  );
}

function sectionA(b: Bulletin | null, date: string): HTMLElement {
  return h(
    'section.wbsec',
    { dataset: { sec: 'a' } },
    secHead('A', '伤亡与战损电报', b ? `白厅电报 · ${b.date}` : date),
    b
      ? h(
          'div.wbsec__body',
          null,
          h(
            'div.wbstats',
            null,
            stat('昨日阵亡', n(b.casualties_today), '英军与盟军', b.casualties_today >= 700 ? 'bad' : 'warn'),
            stat('累计阵亡', n(b.casualties_total), `战至 ${b.date}`, 'mute'),
            stat('平民伤亡', n(b.civilian_today), `累计 ${n(b.civilian_total)}`, b.civilian_today >= 60 ? 'bad' : 'warn'),
            stat('敌军损失', n(b.enemy_losses_today), '昨日', 'mute'),
            stat('商船损失', `${b.sunk_today_kt.toFixed(1)}`, '千吨 · 昨日', b.sunk_today_kt >= 15 ? 'bad' : 'warn'),
          ),
          b.headline_note ? h('p.wbsec__lede.t-kai', null, b.headline_note) : null,
        )
      : h('p.wbsec__empty.t-kai', null, '今天还没有电报：推进到下一个早晨，白厅会把昨天的战损送上来。'),
  );
}

function changeRow(c: TerritoryChange): HTMLElement {
  return h(
    'article.wbchange',
    { dataset: { fell: String(c.fell) } },
    h('span.wbchange__flag', null, c.fell ? '失守' : '光复'),
    h(
      'div.wbchange__text',
      null,
      h('b.wbchange__name', null, c.region_name),
      h('p.t-kai', null, c.summary || (c.fell ? `${c.region_name}落入敌手。` : `${c.region_name}重新回到我们手里。`)),
    ),
    h('span.wbchange__date.t-num', null, c.date ?? ''),
    h(
      'button.btn.btn--sm.btn--paper',
      { type: 'button', title: '让地图飞到这一带并高亮', onClick: () => store.focusRegion(c.region_id) },
      icon('pin'),
      '地图定位',
    ),
  );
}

function battleRow(x: ActiveBattle): HTMLElement {
  const intensity = Math.max(0, Math.min(1, x.intensity ?? 0.6));
  const word = intensity >= 0.75 ? '激战' : intensity >= 0.45 ? '交火' : '对峙';
  const kindZh = x.kind === 'sea' ? '海战' : x.kind === 'air' ? '空战' : '陆战';
  const progress = battleProgressOf(x);
  const mods = Array.isArray(x.modifiers) ? x.modifiers.filter((m): m is string => typeof m === 'string' && !!m) : [];
  const where = x.status_zh || `${x.theater_name ? `${x.theater_name}战区 · ` : ''}${kindZh} · ${word}`;
  return h(
    'article.wbbattle',
    { dataset: { intensity: intensity >= 0.75 ? 'fierce' : 'normal', kind: x.kind ?? 'land' } },
    h('span.wbbattle__dot', { 'aria-hidden': 'true' }),
    h(
      'div.wbbattle__text',
      null,
      h('div.wbbattle__head', null,
        h('b.wbbattle__name', null, x.region_name),
        h('span.wbbattle__where.t-kai', null, where)),
      h('div.wbbattle__sides', null,
        h('span.wbbattle__side.wbbattle__side--axis', null, h('i', null, '攻'), x.attacker_name || '敌军'),
        h('span.wbbattle__side.wbbattle__side--allied', null, h('i', null, '守'), x.defender_name || '我军')),
      h('div.wbbattle__bar', null, h('i', { style: `width:${progress}%` }), h('span.t-num', null, `我军推进 ${Math.round(progress)}%`)),
      x.allied_loss_today || x.axis_loss_today
        ? h('div.wbbattle__losses.t-kai', null,
          x.allied_loss_today ? h('span', null, `我军今日：${x.allied_loss_today}`) : null,
          x.axis_loss_today ? h('span', null, `敌军今日：${x.axis_loss_today}`) : null)
        : null,
      mods.length ? h('div.wbbattle__mods', null, mods.map((m) => h('span.wbbattle__mod', { class: modifierDir(m) === 'up' ? 'is-up' : undefined }, m))) : null,
      x.note ? h('p.t-kai', null, x.note) : null,
    ),
    h(
      'button.btn.btn--sm.btn--red',
      { type: 'button', title: '直达战场：地图定位并打开战地指挥卡', onClick: () => store.openBattle(battleIdOf(x)) },
      '直达战场',
      h('span.btn__icon', null, icon('arrow')),
    ),
  );
}

function sectionB(b: Bulletin | null, changes: TerritoryChange[]): HTMLElement {
  const battles = b?.active_battles ?? [];
  return h(
    'section.wbsec',
    { dataset: { sec: 'b' } },
    secHead('B', '失守与易手警报', changes.length ? `${changes.length} 处 · 近 3 天` : '近 3 天无易手'),
    h(
      'div.wbsec__body',
      null,
      changes.length
        ? h('div.wbchanges', null, changes.map(changeRow))
        : h('p.wbsec__empty.t-kai', null, '近三天没有哪块地易手。'),
      h('h4.wbsec__sub', null, `正在激战的前线${battles.length ? `（${battles.length} 处）` : ''}`),
      battles.length
        ? h('div.wbbattles', null, battles.map(battleRow))
        : h('p.wbsec__empty.t-kai', null, '眼下没有正在交火的前线。'),
    ),
  );
}

function sectionC(d: Directive | null): HTMLElement {
  if (!d) {
    return h(
      'section.wbsec',
      { dataset: { sec: 'c' } },
      secHead('C', '眼下头等大事', null),
      h('p.wbsec__empty.t-kai', null, '眼下没有哪件事特别要命：照常批呈文、看地图。'),
    );
  }
  const pct = Math.round(directivePct(d));
  return h(
    'section.wbsec.wbsec--directive',
    { dataset: { sec: 'c', urgency: d.urgency } },
    secHead('C', '眼下头等大事', `${URGENCY_ZH[d.urgency]} · 还剩 ${d.days_left} 天`),
    h(
      'div.wbsec__body',
      null,
      h('h4.wbdirective__title', null, d.title),
      h(
        'div.wbdirective__bar',
        null,
        h('i', { style: `width:${pct}%` }),
        h('span.t-num', null, `${Math.round(d.progress)} / ${Math.round(d.target)}`),
      ),
      d.why ? h('p.wbdirective__why.t-kai', null, d.why) : null,
      h(
        'ol.wbsteps',
        null,
        d.steps.map((step, i) =>
          h(
            'li.wbstep',
            null,
            h('span.wbstep__no.t-num', null, String(i + 1)),
            h('span.wbstep__label', null, step.label),
            h(
              'button.btn.btn--sm.btn--brass',
              { type: 'button', title: '一步直达', onClick: () => store.runDirectiveStep(step) },
              '照办',
              h('span.btn__icon', null, icon('arrow')),
            ),
          ),
        ),
      ),
    ),
  );
}

export function DailyBulletin(): Component {
  const body = h('div.wb__body');
  const head = h('header.wb__head');
  const panel = h(
    'div.wb__panel.paper',
    { role: 'dialog', 'aria-modal': 'true', 'aria-label': '白厅每日战报与今日要务' },
    head,
    body,
  );
  const el = h('div.wb', { hidden: true }, panel);
  let wasOpen = false;
  let lastFocus: 'report' | 'directive' = 'report';

  el.addEventListener('click', (ev) => {
    if (ev.target === el) store.closeBulletin();
  });
  document.addEventListener('keydown', (ev) => {
    if (ev.key !== 'Escape' || !store.ui.bulletinOpen) return;
    store.closeBulletin();
  });

  function render(): void {
    const s: State | null = store.state;
    const open = store.ui.bulletinOpen && !!s;
    el.hidden = !open;
    if (!open || !s) {
      wasOpen = false;
      return;
    }
    const b = bulletinOf(s);
    const d = directiveOf(s);
    const changes = recentTerritoryChanges(s);
    memo(head, `${b?.date ?? ''}|${changes.length}`, () => [
      h('span.wb__seal', { 'aria-hidden': 'true' }, icon('bulletin')),
      h(
        'div.wb__titles',
        null,
        h('h2.wb__title', null, '白厅每日战报与今日要务'),
        h('span.wb__sub.t-type', null, `WHITEHALL DAILY · ${b?.date ?? s.time.date}`),
      ),
      h('button.wb__x', { type: 'button', 'aria-label': '关闭战报', title: '关闭（Esc）', onClick: () => store.closeBulletin() }, icon('close')),
    ]);
    // 签名取战报 / 要务的实际内容而不是 s.rev：弹窗开着时赶上一次 tick，不必整篇重建
    memo(body, `${b?.date ?? ''}|${s.time.date}|${JSON.stringify(changes)}|${JSON.stringify(b?.active_battles ?? null)}|${JSON.stringify(d ?? null)}`, () => [sectionA(b, s.time.date), sectionB(b, changes), sectionC(d)]);
    if (!wasOpen || lastFocus !== store.ui.bulletinFocus) {
      const want = store.ui.bulletinFocus === 'directive' ? 'c' : 'a';
      const target = body.querySelector<HTMLElement>(`[data-sec="${want}"]`);
      if (target) body.scrollTop = Math.max(0, target.offsetTop - body.offsetTop - 4);
      else body.scrollTop = 0;
    }
    wasOpen = true;
    lastFocus = store.ui.bulletinFocus;
  }

  return { el, update: render };
}