// 选项卡：数字键 1–9、hint、语气色、锁定态。
import type { SceneOption } from '../types';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { TONE_ZH } from '../util/format';

export interface ChoiceList {
  el: HTMLElement;
  show(options: SceneOption[], onPick: (option: SceneOption) => void): void;
  hide(): void;
  nudge(): void;
  pick(index: number): void;
}

export function ChoiceList(): ChoiceList {
  const list = h('div.choices__list', { role: 'group', 'aria-label': '选项' });
  const el = h('div.choices', { hidden: true }, h('div.choices__label.t-label', null, '你的决定'), list);
  let current: SceneOption[] = [];
  let pickFn: (o: SceneOption) => void = () => {};

  el.addEventListener('click', (ev) => {
    const btn = (ev.target as HTMLElement).closest<HTMLButtonElement>('.choice');
    if (!btn) return;
    ev.stopPropagation();
    const idx = Number(btn.dataset.index);
    const opt = current[idx];
    if (opt) pickFn(opt);
  });

  return {
    el,
    show(options, onPick) {
      current = options;
      pickFn = onPick;
      list.textContent = '';
      options.forEach((o, i) => {
        list.appendChild(
          h(
            'button.choice',
            {
              type: 'button',
              class: o.locked ? 'is-locked' : '',
              dataset: { tone: o.tone, index: String(i) },
              style: `--i:${i}`,
              'aria-disabled': String(o.locked),
              title: o.locked ? o.lock_reason : o.hint,
            },
            h('span.choice__key.t-type', null, String(i + 1)),
            h(
              'span.choice__text',
              null,
              h('span.choice__label', null, o.label),
              h('span.choice__hint.t-kai', null, o.locked ? o.lock_reason || '此路不通' : o.hint),
            ),
            o.locked
              ? h('span.choice__lock', null, icon('lock'))
              : h('span.choice__tone.t-type', null, TONE_ZH[o.tone] ?? o.tone),
          ),
        );
      });
      el.hidden = false;
      el.classList.remove('is-nudge');
    },
    hide() {
      el.hidden = true;
      current = [];
    },
    nudge() {
      el.classList.remove('is-nudge');
      void el.offsetWidth;
      el.classList.add('is-nudge');
    },
    pick(index) {
      const o = current[index];
      if (o) pickFn(o);
    },
  };
}
