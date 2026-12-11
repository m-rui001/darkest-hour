// toast 区：右下角便签式通知（贴在地图区右下、红盒子左侧），可堆叠、自动消失、悬停暂停。
// 位置原则：绝不压住任何按钮 —— 红盒子在右侧、房间标签在左侧、地图工具栏在上方，
// 只有地图右下角（比例尺 / 指北针一带）是纯装饰区。
import type { Component } from '../store';
import { store } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';

interface Item { id: number; text: string; kind: string; left: number }

// 比 store 自己的 4.2s 轮播长：这样连续来的几条能真的叠在一起，而不是一条顶掉一条
const LIFE = 9000;
const LIFE_ERR = 12000;
const MAX = 4;

export function Toasts(): Component {
  const el = h('div.toasts', { 'aria-live': 'polite' });
  const stack: Item[] = [];
  const seen = new Set<number>();
  const closed = new Set<number>();
  let hovered = false;
  let lastSig = '';

  function render(): void {
    el.replaceChildren(
      ...stack.map((t) =>
        h(
          'div.toast.paper',
          { class: t.kind === 'error' ? 'is-error' : '', dataset: { id: String(t.id) } },
          h('span.toast__bar'),
          h('div.toast__body', null, t.kind === 'error' ? h('span.toast__label.t-label', null, '无法执行') : null, h('p.toast__text.t-kai', null, t.text)),
          h('button.toast__x', {
            type: 'button',
            'aria-label': '关闭',
            onClick: () => { closed.add(t.id); store.dismissToast(t.id); drop(t.id); },
          }, icon('close')),
        ),
      ),
    );
    lastSig = stack.map((t) => t.id).join(',');
  }

  function drop(id: number): void {
    const i = stack.findIndex((t) => t.id === id);
    if (i < 0) return;
    stack.splice(i, 1);
    render();
  }

  // 悬停暂停：鼠标停在通知上时不再倒计时（× 按钮仍然可点）
  el.addEventListener('pointerenter', () => { hovered = true; });
  el.addEventListener('pointerleave', () => { hovered = false; });
  window.setInterval(() => {
    if (hovered || !stack.length) return;
    let changed = false;
    for (let i = stack.length - 1; i >= 0; i--) {
      stack[i].left -= 250;
      if (stack[i].left <= 0) { stack.splice(i, 1); changed = true; }
    }
    if (changed) render();
  }, 250);

  /** 通知条贴在左下角：让开地图室左侧的标签栏（其他房间没有这一栏，就贴左边）。
   *  这个 CSS 变量只有这一处写——两个地方各写各的会互相覆盖。
   *  量位置要读布局（getBoundingClientRect 会强制同步布局），而 update() 每来一次 store 广播就跑一次——
   *  每一次 tick 都被迫把整份文档重排一遍。改成只在"房间 / 地图全屏"真的变了时才量。 */
  let placeSig = '';
  function place(force = false): void {
    const sig = `${store.ui.room}|${document.documentElement.dataset.mapfull ?? ''}`;
    if (!force && sig === placeSig) return;
    const apply = (left: number): void => {
      const v = `${left}px`;
      if (document.documentElement.style.getPropertyValue('--toast-left') !== v) {
        document.documentElement.style.setProperty('--toast-left', v);
      }
    };
    /** 量得到才返回 true。地图室开着但标签栏还藏在启动画面后面时量不到——这次不算数，等下一次广播再量，
     *  否则会把"贴左边"这个错值一直缓存下去。 */
    const measure = (): boolean => {
      const rail = document.querySelector<HTMLElement>('.maproom__rail');
      if (!rail || store.ui.room !== 'map') { apply(0); return true; }
      if (rail.offsetParent === null) return false;
      apply(Math.round(rail.getBoundingClientRect().right));
      return true;
    };
    // 量不到就不缓存、也不开定时器：下一次 store 广播（update）会再量。
    // 量到了才补一次延时重量——标签栏在地图全屏时收起、房间切换有淡入，切换的瞬间量到的是中间状态。
    if (measure()) {
      placeSig = sig;
      window.setTimeout(() => place(true), 450);
    } else {
      placeSig = '';
    }
  }
  window.addEventListener('resize', () => place(true), { passive: true });

  return {
    el,
    update() {
      place();
      let changed = false;
      for (const t of store.ui.toasts) {
        if (seen.has(t.id) || closed.has(t.id)) continue;
        seen.add(t.id);
        stack.push({ id: t.id, text: t.text, kind: t.kind ?? 'info', left: t.kind === 'error' ? LIFE_ERR : LIFE });
        if (stack.length > MAX) stack.shift();
        changed = true;
      }
      if (changed) render();
      else if (stack.map((t) => t.id).join(',') !== lastSig) render();
    },
  };
}
