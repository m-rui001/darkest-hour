// 人物详情：点开才看得到全部关系条与生平。列表页只留姓名、身份与一条信任条。
import type { Person, State } from '../types';
import { h } from '../dom';
import { icon } from './icons';
import { isDeceased, isUnborn, moodZh, portrait, relBars, relationBadge, stageZh, whereZh } from '../util/people';
import { isFamily } from '../util/interactions';
import { feelOf } from '../util/v2';

/**
 * 关系徽章：家人用「亲近 / 挂念 / 疏远 / 冷淡 / 积怨」，非家人用「投契 / 尚可共处 / 客气 / 存疑 / 敌意」。
 * 已逝者与未出生者不给任何关系标签（返回一个隐藏的空徽章，保持调用方类型不变）。
 */
export function feelBadge(p: Person, s?: State | null): HTMLElement {
  if (isDeceased(p) || isUnborn(p)) {
    return h('span.feel.feel--none', { hidden: true, 'aria-hidden': 'true' });
  }
  const f = feelOf(p, s);
  // 丘吉尔本人：只给一枚黄铜「首相 · 本人」徽记，绝不显示好恶文案（契约 24 §3.4）
  if (f.feel === 'self') {
    return h('span.feel.feel--self', { dataset: { feel: 'self' }, title: '这是你自己：没有好恶，也不做自我交易' }, h('span.feel__text', null, f.zh));
  }
  const rel = relationBadge(p, isFamily(p));
  if (!rel) return h('span.feel.feel--none', { hidden: true, 'aria-hidden': 'true' });
  return h(
    'span.feel',
    { dataset: { feel: rel.feel, tone: rel.tone }, title: rel.tip },
    rel.tone === 'warm' ? icon('quill') : rel.tone === 'hostile' ? icon('warning') : null,
    h('span.feel__text', null, rel.label),
  );
}

export function openPersonSheet(p: Person): void {
  const close = (): void => {
    el.classList.add('is-leaving');
    window.setTimeout(() => el.remove(), 180);
    window.removeEventListener('keydown', onKey);
  };
  const onKey = (ev: KeyboardEvent): void => {
    if (ev.key === 'Escape') close();
  };
  const panel = h(
    'div.psheet__panel.paper',
    { role: 'dialog', 'aria-modal': 'true', 'aria-label': p.name },
    h(
      'header.psheet__head',
      null,
      h('div.psheet__titles', null, h('h2.psheet__name', null, p.name), h('span.psheet__role.t-kai', null, p.role), feelBadge(p), isDeceased(p) ? h('span.stamp', null, '已逝') : null),
      h('button.psheet__x', { type: 'button', 'aria-label': '关闭', onClick: close }, icon('close')),
    ),
    h(
      'div.psheet__body',
      null,
      portrait(p, 'psheet__portrait'),
      h(
        'div.psheet__main',
        null,
        isDeceased(p) || isUnborn(p) ? null : relBars(p),
        h(
          'div.psheet__meta',
          null,
          h('span.chip', null, stageZh(p.stage)),
          h('span.chip', null, whereZh(p)),
          ...[moodZh(p.mood), ...(p.traits ?? [])]
            .filter((t, i, arr) => arr.indexOf(t) === i)
            .map((t) => h('span.chip.chip--trait', null, t)),
        ),
        h('p.psheet__bio.t-kai', null, p.bio || ''),
      ),
    ),
  );
  const el = h('div.psheet', { onClick: (ev: Event) => { if (ev.target === el) close(); } }, panel);
  document.body.append(el);
  window.addEventListener('keydown', onKey);
}
