// 顶栏：日期页 + 房间切换 + 四个大数 + 工具按钮 + 速度控制。一行放下，不再重叠。
import type { Component } from '../store';
import { store } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { DatePage } from './DatePage';
import { BigNumbers } from './BigNumbers';
import { SpeedControl } from './SpeedControl';
import { RoomTabs } from './RoomTabs';
import { isModalOpen, modalActions } from '../scene/SceneModals';
import { applyScale, currentScale, restoreScale, toggleFocusMode, toggleFullscreen } from './uiPrefs';

export function TopBar(): Component {
  const date = DatePage();
  const stats = BigNumbers();
  const speed = SpeedControl();
  const tabs = RoomTabs();

  restoreScale();

  const tool = (label: string, title: string, onClick: () => void, ico?: string): HTMLElement => {
    const b = h('button.btn.btn--sm.topbar__tool', { type: 'button', title, 'aria-label': title, onClick }, ico ? h('span.btn__icon', null, icon(ico)) : label);
    return b;
  };
  const exitFocus = h('button.focusexit', { type: 'button', 'aria-label': '退出专注模式', onClick: toggleFocusMode }, '退出专注');
  document.body.append(exitFocus);
  window.addEventListener('keydown', (ev: KeyboardEvent) => {
    if (ev.defaultPrevented || ev.repeat || ev.ctrlKey || ev.altKey || ev.metaKey) return;   // Ctrl+F / Cmd+Z 不是我们的
    const t = ev.target as HTMLElement | null;
    if (t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.isContentEditable)) return;
    if (store.ui.title || isModalOpen() || document.querySelector('[aria-modal="true"]:not([hidden])')) return;
    const k = ev.key.toLowerCase();
    if (k === 'z') toggleFocusMode();
    // 地图全屏时 F 归地图（收起地图全屏），否则两个监听器会同时触发：一个进窗口全屏、一个退地图全屏
    else if (k === 'f' && document.documentElement.dataset.mapfull !== 'true') toggleFullscreen();
  });

  const el = h(
    'header.topbar',
    null,
    h('div.topbar__main', null,
      h('div.topbar__left', null, date.el),
      h('div.topbar__mid', null, tabs.el),
      h('div.topbar__center', null, stats.el),
      h('div.topbar__right', null,
        tool('?', '怎么玩', () => modalActions.openHelp()),
        tool('存档', '存档（S）', () => modalActions.openSave()),
        tool('设置', '设置（O）', () => modalActions.openSettings()),
        tool('A−', '缩小界面', () => applyScale(currentScale() - 1.5)),
        tool('A＋', '放大界面', () => applyScale(currentScale() + 1.5)),
        tool('', '全屏（F）', toggleFullscreen, 'fullscreen'),
        speed.el)),
  );

  return {
    el,
    update() {
      const s = store.state;
      if (s) { el.dataset.phase = s.time.phase; el.dataset.difficulty = s.game.difficulty ?? 'standard'; }
      date.update();
      stats.update();
      speed.update();
      tabs.update();
    },
  };
}
