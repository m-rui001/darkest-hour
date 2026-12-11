// 标题画面：打开游戏先看到它。新游戏 / 继续 / 读取存档 / 设置 / 素材来源 / 退出。
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import * as api from '../api';
import { modalActions, isModalOpen } from '../scene/SceneModals';
import { PHASE_ZH } from '../util/format';

interface Slot {
  slot: string;
  empty: boolean;
  date?: string;
  phase?: string;
  headline?: string;
}

/** 独立窗口（WebView2）里才能真正关掉窗口；浏览器标签页关不掉。 */
function isStandalone(): boolean {
  return !!(window as unknown as { chrome?: { webview?: unknown } }).chrome?.webview;
}

export function TitleScreen(): Component {
  const menu = h('nav.title__menu', { 'aria-label': '主菜单' });
  // 菜单区可滚动；内容比窗口高时整体等比缩小（fit），绝不裁切标题、绝不让 footer 压住菜单
  const main = h('div.title__main');
  const inner = h(
    'div.title__inner',
    null,
    h(
      'div.title__head',
      null,
      h('span.title__kicker.t-type', null, '1940 — 1945'),
      h('h1.title__name', null, '至暗时刻'),
      h('p.title__en', null, 'The Black Dog'),
      h('hr.brass-rule.title__rule'),
      h('p.title__tag.t-kai', null, '一九四〇年五月十日。法国正在崩溃。你六十五岁，刚刚成为首相。'),
    ),
    menu,
  );
  main.append(inner);
  const ver = h('span.title__ver.t-type');
  const el = h(
    'div.title',
    { hidden: true, role: 'dialog', 'aria-modal': 'true', 'aria-label': '至暗时刻' },
    h('div.title__bg'),
    h('div.title__beam.title__beam--a', { 'aria-hidden': 'true' }),
    h('div.title__beam.title__beam--b', { 'aria-hidden': 'true' }),
    h('div.title__beam.title__beam--c', { 'aria-hidden': 'true' }),
    h('div.title__fog', { 'aria-hidden': 'true' }),
    h('div.title__shade'),
    h('div.title__grain', { 'aria-hidden': 'true' }),
    main,
    h(
      'footer.title__foot',
      null,
      h('p', null, '对话与内心活动为基于史料的文学再现。丘吉尔是否患有双相障碍属回顾性推断，学界仍有争议。'),
      ver,
    ),
  );

  let slots: Slot[] = [];
  let asked = false;
  let confirmNew = false;
  let difficulty: 'standard' | 'hard' = 'standard';
  let syncedDiff = false;

  const DIFF_NOTES: Record<'standard' | 'hard', string> = {
    standard: '全难度共用同一套剧情，走哪条线只看你打出来的战局。德军攻势与情绪起伏按史实节奏推进。',
    hard: '同一套战局剧情，但德军海陆空攻势、大西洋潜艇与情绪大起大落显著加重；伦敦失守政府北迁后仍留有反攻生路。',
  };

  function latest(): Slot | null {
    const filled = slots.filter((s) => !s.empty && s.date);
    if (!filled.length) return null;
    const auto = filled.find((s) => s.slot === 'auto');
    if (auto) return auto;
    return filled.sort((a, b) => (a.date! < b.date! ? 1 : -1))[0];
  }

  function pickDifficulty(next: 'standard' | 'hard'): void {
    if (difficulty === next) return;
    difficulty = next;
    render();
  }

  function startNew(): void {
    // 这一局还没动过：直接开始；动过了要再点一次确认，免得误触丢掉进度（自动存档不受影响）
    const fresh = store.fresh;
    if (!fresh && !confirmNew) {
      confirmNew = true;
      render();
      window.setTimeout(() => { confirmNew = false; render(); }, 3500);
      return;
    }
    confirmNew = false;
    const curDiff = store.state?.game.difficulty ?? 'standard';
    if (!fresh || difficulty !== curDiff) void store.send({ cmd: 'restart', difficulty });
    store.setUI({ title: false });
  }

  function render(): void {
    const cont = latest();
    const s = store.state;
    if (s && !syncedDiff) {
      syncedDiff = true;
      difficulty = s.game.difficulty === 'hard' ? 'hard' : 'standard';
    }
    ver.textContent = s ? `v${s.game.version}` : '';
    memo(menu, `${cont?.slot}|${cont?.date}|${store.fresh}|${confirmNew}|${difficulty}`, () => {
      const items: HTMLElement[] = [];
      if (cont) {
        items.push(h('button.title__btn.is-primary', {
          type: 'button',
          onClick: () => void store.load(cont.slot).then((ok) => { if (ok) store.setUI({ title: false }); }),
        }, h('span', null, '继续'), h('span.title__sub', null, `${cont.slot === 'auto' ? '' : `存档 ${cont.slot} · `}${cont.date} · ${PHASE_ZH[(cont.phase ?? 'morning') as keyof typeof PHASE_ZH] ?? ''}`)));
      }
      items.push(h('button.title__btn', { type: 'button', class: cont ? '' : 'is-primary', onClick: startNew },
        h('span', null, confirmNew ? '再点一次：放弃当前进度' : '新游戏'),
        !store.fresh ? h('span.title__sub', null, confirmNew ? '' : '从头开始') : null));
      items.push(
        h(
          'div.title__diff',
          { role: 'group', 'aria-label': '新游戏难度' },
          h(
            'div.title__diff-row',
            null,
            h('button.title__diff-opt', {
              type: 'button',
              class: difficulty === 'standard' ? 'is-on' : '',
              'aria-pressed': String(difficulty === 'standard'),
              onClick: () => pickDifficulty('standard'),
            }, '史实标准'),
            h('button.title__diff-opt.title__diff-opt--hard', {
              type: 'button',
              class: difficulty === 'hard' ? 'is-on' : '',
              'aria-pressed': String(difficulty === 'hard'),
              onClick: () => pickDifficulty('hard'),
            }, '至暗绝境（困难）'),
          ),
          h('p.title__diff-note', null, DIFF_NOTES[difficulty]),
        ),
      );
      items.push(h('button.title__btn', { type: 'button', onClick: () => modalActions.openSave() }, h('span', null, '读取存档')));
      items.push(h('button.title__btn', { type: 'button', onClick: () => modalActions.openGallery() }, h('span', null, '插画收藏')));
      items.push(h('button.title__btn', { type: 'button', onClick: () => modalActions.openSettings() }, h('span', null, '设置')));
      items.push(h('button.title__btn', { type: 'button', onClick: () => modalActions.openCredits() }, h('span', null, '素材来源')));
      if (isStandalone()) items.push(h('button.title__btn', { type: 'button', onClick: () => window.close() }, h('span', null, '退出')));
      return items;
    });
    fit();
  }

  /**
   * 矮窗口 / 界面放大（A＋）时把标题区整体等比缩小到可用高度内。
   * 用 zoom 而不是 transform：zoom 会真的改布局尺寸，不会留下一个假滚动条。
   * 浏览器不支持 zoom 时退回 .title__main 自己的滚动条（overflow-y:auto）。
   */
  function fit(): void {
    if (el.hidden) return;
    inner.style.zoom = '';
    const cs = getComputedStyle(main);
    const avail = main.clientHeight - parseFloat(cs.paddingTop) - parseFloat(cs.paddingBottom);
    const need = inner.scrollHeight;
    if (avail > 0 && need > avail) inner.style.zoom = String(Math.max(0.45, avail / need));
  }
  window.addEventListener('resize', fit);
  void document.fonts?.ready.then(() => fit());

  // 回车 / 空格 = 第一项（继续，否则新游戏）
  window.addEventListener('keydown', (ev: KeyboardEvent) => {
    if (el.hidden || isModalOpen()) return;
    if (ev.defaultPrevented || ev.repeat || ev.ctrlKey || ev.altKey || ev.metaKey) return;
    if (ev.key !== 'Enter' && ev.key !== ' ') return;
    // 焦点已经在某个菜单项上：回车 / 空格本来就触发它，再点一次"第一项"就是误触
    const t = ev.target as HTMLElement | null;
    if (t && (t.tagName === 'BUTTON' || t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.isContentEditable)) return;
    ev.preventDefault();
    const first = menu.querySelector<HTMLElement>('button.title__btn');
    first?.click();
  });

  return {
    el,
    update() {
      const show = store.ui.title && store.ui.booted && !!store.state;
      el.hidden = !show;
      if (!show) { inner.style.zoom = ''; return; }
      if (!asked) {
        asked = true;
        void api.listSlots().then((r) => { slots = r as Slot[]; render(); });
      }
      render();
    },
  };
}
