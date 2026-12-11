// 快捷菜单：自动 / 快进 / 日记 / 存档 / 设置（+ 可跳过场景的"跳过"）。
import { h } from '../dom';
import { icon } from '../ui/icons';

export interface QuickMenu {
  el: HTMLElement;
  setAuto(on: boolean): void;
  setSkip(on: boolean): void;
  setSkippable(on: boolean): void;
}

export interface QuickHandlers {
  onAuto(): void;
  onSkip(): void;
  onSkipScene(): void;
  onBacklog(): void;
  onDiary(): void;
  onSave(): void;
  onSettings(): void;
}

export function QuickMenu(handlers: QuickHandlers): QuickMenu {
  const mk = (name: string, ico: string, label: string, key: string, fn: () => void): HTMLButtonElement =>
    h(
      'button',
      { class: 'qbtn', type: 'button', title: `${label}（${key}）`, onClick: (ev: Event) => { ev.stopPropagation(); fn(); } },
      h('span.qbtn__icon', null, icon(ico)),
      h('span.qbtn__label', null, label),
    );

  const auto = mk('auto', 'auto', '自动', 'A', handlers.onAuto);
  const skip = mk('skip', 'skip', '快进', '按住 Ctrl', handlers.onSkip);
  const skipScene = mk('skipScene', 'advance', '跳过', 'C 级场景', handlers.onSkipScene);
  const backlog = mk('backlog', 'report', '回顾', 'L', handlers.onBacklog);
  const diary = mk('diary', 'diary', '日记', 'D', handlers.onDiary);
  const save = mk('save', 'save', '存档', 'S', handlers.onSave);
  const settings = mk('settings', 'settings', '设置', 'O', handlers.onSettings);

  const el = h('nav.quick', { 'aria-label': '快捷菜单' }, auto, skip, skipScene, h('span.quick__sep'), backlog, diary, save, settings);

  return {
    el,
    setAuto(on) {
      auto.classList.toggle('is-on', on);
      auto.setAttribute('aria-pressed', String(on));
    },
    setSkip(on) {
      skip.classList.toggle('is-on', on);
      skip.setAttribute('aria-pressed', String(on));
    },
    setSkippable(on) {
      skipScene.hidden = !on;
    },
  };
}
