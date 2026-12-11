// 速度控制：暂停 / 1× / 2× / 3× + "推进"按钮。
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { PHASE_TIME, PHASE_ZH, nextPhase } from '../util/format';
import { isModalOpen } from '../scene/SceneModals';

const SPEEDS = [1, 2, 3];

/** 有任何对话框 / 弹层开着：键盘不该越过它去推进时间。 */
function dialogOpen(): boolean {
  if (isModalOpen() || store.ui.bulletinOpen) return true;
  for (const d of document.querySelectorAll<HTMLElement>('[aria-modal="true"], .modal, .ending, .scene, .bulletin, .psheet')) {
    if (d.hidden || d.getClientRects().length === 0) continue;
    return true;
  }
  return false;
}

export function SpeedControl(): Component {
  const pauseBtn = h('button.btn.speed__pause', { type: 'button', onClick: () => void togglePause() });
  const seg = h('div.speed__seg', { role: 'group', 'aria-label': '自动推进速度' });
  const advanceBtn = h('button.btn.btn--red.speed__advance', { type: 'button', onClick: () => void store.send({ cmd: 'advance' }) });
  const status = h('div.speed__status.t-type');
  const el = h('div.speed', null, h('div.speed__row', null, pauseBtn, seg, advanceBtn), status);

  function togglePause(): void {
    const s = store.state;
    if (!s) return;
    void store.send({ cmd: s.time.paused ? 'resume' : 'pause' });
  }

  function setSpeed(value: number): void {
    const s = store.state;
    if (!s) return;
    if (s.time.paused) void store.send({ cmd: 'resume' });
    void store.send({ cmd: 'speed', value });
  }

  // 空格 / 回车 = 推进（按钮提示里写了，房间里也得真能用）。
  // 场景开着时由场景层处理；这里只管没有场景的情况，并避开标题画面、弹窗与表单控件。
  window.addEventListener('keydown', (ev) => {
    if (ev.key !== ' ' && ev.key !== 'Enter') return;
    if (ev.defaultPrevented || ev.repeat || ev.ctrlKey || ev.altKey || ev.metaKey) return;
    const s = store.state;
    if (!s || s.scene || store.ui.title) return;
    const t = ev.target as HTMLElement | null;
    const tag = t?.tagName ?? '';
    if (tag === 'BUTTON' || tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'SELECT' || t?.isContentEditable) return;   // 焦点在按钮上：空格本来就触发它
    if (dialogOpen()) return;
    ev.preventDefault();
    void store.send({ cmd: 'advance' });
  });

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const t = s.time;
      const busy = !!s.scene;
      const label = t.paused ? '继续' : '暂停';
      memo(pauseBtn, `${t.paused}`, () => [
        h('span.btn__icon', null, icon(t.paused ? 'play' : 'pause')),
        h('span', null, label),
      ]);
      pauseBtn.setAttribute('aria-pressed', String(!t.paused));
      pauseBtn.classList.toggle('is-on', !t.paused);
      pauseBtn.title = t.paused ? '恢复自动推进' : '暂停自动推进';

      memo(seg, String(t.speed), () =>
        SPEEDS.map((v) =>
          h(
            'button.speed__btn',
            {
              type: 'button',
              class: v === t.speed ? 'is-on' : '',
              title: `每 ${6 / v} 秒自动推进一个阶段`,
              'aria-pressed': String(v === t.speed),
              onClick: () => setSpeed(v),
            },
            `${v}×`,
          ),
        ),
      );

      const np = nextPhase(t.phase);
      memo(advanceBtn, `${busy}|${np}`, () => [
        h('span', null, busy ? '场景中' : '推进'),
        h('span.btn__icon', null, icon('advance')),
      ]);
      advanceBtn.title = busy ? '场景进行中：先读完并做出决定' : `推进到${PHASE_ZH[np]} ${PHASE_TIME[np]}（空格 / 回车）`;
      advanceBtn.toggleAttribute('disabled', busy);

      const interval = (6 / Math.max(1, t.speed)).toFixed(1).replace(/\.0$/, '');
      memo(status, `${t.paused}|${t.speed}|${busy}|${np}`, () =>
        h('span', null, busy
          ? '场景进行中 · 时间停止'
          : t.paused
            ? `已暂停 · 下一段 ${PHASE_ZH[np]} ${PHASE_TIME[np]}`
            : `自动推进 · 每 ${interval} 秒一段 · 下一段 ${PHASE_ZH[np]} ${PHASE_TIME[np]}`),
      );
    },
  };
}
