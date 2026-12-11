// 本时段简报条：每次点「推进」后，列出这几个小时里真正发生的事。
// 消费后端 state.phase_summary（契约 2.3）；后端没给就按眼前的状态兜底几条，绝不空着。
import type { PhaseSummaryItem, State } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { PHASE_ZH } from '../util/format';

const KIND_ICON: Record<string, string> = {
  war: 'map', box: 'box', family: 'chartwell', intel: 'focus', politics: 'cabinet', mind: 'dog',
};
const KIND_ZH: Record<string, string> = {
  war: '前线', box: '呈文', family: '家人', intel: '情报', politics: '政局', mind: '心境',
};

/** 后端没给 phase_summary（旧版本 / 读旧档）时，按眼前的状态凑几条具体的。 */
function fallback(s: State): PhaseSummaryItem[] {
  const out: PhaseSummaryItem[] = [];
  const pending = s.box.filter((b) => b.requires_decision && !b.read).length;
  const unread = s.box.filter((b) => !b.read).length;
  if (pending) out.push({ kind: 'box', text: `红盒子里有 ${pending} 份呈文等你批` });
  else if (unread) out.push({ kind: 'box', text: `红盒子里还有 ${unread} 份没拆` });
  const weak = s.war.theaters.filter((t) => !t.foreign && (t.morale < 0.45 || t.control < 0.45));
  if (weak.length) out.push({ kind: 'war', text: `${weak.length} 个战区吃紧：${weak.map((t) => t.name).join('、')}` });
  if (s.mind.warning_signs.length) out.push({ kind: 'mind', text: `先兆：${s.mind.warning_signs.map((w) => w.zh).join('、')}` });
  if (s.mind.sleep_debt >= 2) out.push({ kind: 'mind', text: `睡眠债累计 ${s.mind.sleep_debt.toFixed(1)} 小时` });
  if (!out.length) out.push({ kind: 'politics', text: '这一段没有新的动静' });
  return out;
}

export function PhaseBrief(): Component {
  let expanded = false;
  let lastSig = '';
  const head = h('div.brief__head');
  const list = h('ul.brief__list');
  const more = h('button.brief__more', {
    type: 'button',
    title: '展开 / 收起这一段的全部条目',
    onClick: () => { expanded = !expanded; store.emit(); },
  });
  const el = h('div.brief', { role: 'status', 'aria-live': 'polite' }, head, list, more);

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const src = s.phase_summary && s.phase_summary.length ? s.phase_summary : fallback(s);
      const items = src.slice(0, 6);
      const shown = expanded ? items : items.slice(0, 2);
      const rest = items.length - 2;
      const clock = s.phase_clock;

      memo(head, `${s.time.date}|${s.time.phase}|${clock?.range ?? ''}`, () => [
        h('span.brief__k', null, '本时段'),
        h('span.brief__phase', null, PHASE_ZH[s.time.phase]),
        h('span.brief__time.t-num', null, clock?.range ?? s.time.time),
      ]);
      memo(list, `${s.time.date}|${s.time.phase}|${expanded}|${items.map((i) => `${i.kind}:${i.text}`).join('|')}`, () =>
        shown.map((it) =>
          h(
            'li.brief__item',
            { dataset: { kind: it.kind }, title: it.text },
            h('span.brief__icon', null, icon(KIND_ICON[it.kind] ?? 'bell')),
            h('span.brief__kind', null, KIND_ZH[it.kind] ?? '动向'),
            h('span.brief__text', null, it.text),
          )),
      );
      memo(more, `${rest}|${expanded}`, () => (rest > 0 ? [expanded ? '收起' : `还有 ${rest} 条`] : []));
      more.hidden = rest <= 0;
      el.classList.toggle('is-expanded', expanded);

      // 新的一段来了：整条轻轻亮一下
      const sig = `${s.time.date}|${s.time.phase}`;
      if (sig !== lastSig) {
        const first = lastSig === '';
        lastSig = sig;
        if (!first) {
          el.classList.remove('is-fresh');
          void el.offsetWidth;
          el.classList.add('is-fresh');
        }
      }
    },
  };
}