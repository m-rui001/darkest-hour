// 日记：只在一个地方。左栏是按天分组的条目（整行可点），右栏是那一天的全文与情绪。
// 房间与场景层弹窗共用这一个视图。
import type { ChartPoint, DiaryEntry, State } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h, type Child } from '../dom';
import { icon } from '../ui/icons';
import { fmtSigned, parseDate } from '../util/format';

const EP_ZH: Record<string, string> = {
  euthymia: '正常', prodrome_mania: '躁狂前驱', prodrome_depression: '抑郁前驱',
  hypomania: '轻躁狂', mania: '躁狂', depression: '抑郁', mixed: '混合', recovery: '恢复', psychotic: '精神病性',
};

interface Day {
  date: string;
  texts: string[];
  point: ChartPoint | null;
}

function group(s: State): Day[] {
  const byDate = new Map<string, string[]>();
  for (const e of (s.diary ?? []) as DiaryEntry[]) {
    const list = byDate.get(e.date) ?? [];
    list.push(e.text);
    byDate.set(e.date, list);
  }
  const chart = new Map((s.mind.chart ?? []).map((c) => [c.d, c]));
  return [...byDate.entries()]
    .sort((a, b) => (a[0] < b[0] ? 1 : a[0] > b[0] ? -1 : 1))
    .map(([date, texts]) => ({ date, texts, point: chart.get(date) ?? null }));
}

function epLevel(ep: string | undefined): string {
  switch (ep) {
    case 'mania':
    case 'hypomania':
      return 'warn';
    case 'depression':
    case 'mixed':
    case 'psychotic':
      return 'bad';
    case 'recovery':
      return 'ok';
    default:
      return 'mute';
  }
}

let selected: string | null = null;

const EMPTY_MARK = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><path d="M12 52c3-12 9-21 18-28 6-5 13-8 21-9-1 8-4 15-9 21-7 9-16 15-28 17z"/><path d="M15 49c7-7 14-14 22-21"/></svg>`;

export function DiaryView(): Component {
  const list = h('aside.diaryv__list', { 'aria-label': '日记条目' });
  const read = h('section.diaryv__read', { 'aria-live': 'polite' });
  const el = h('div.diaryv', null, list, read);

  function render(): void {
    const s = store.state;
    if (!s) return;
    const days = group(s);
    if (!selected || !days.some((d) => d.date === selected)) selected = days[0]?.date ?? null;

    memo(list, `${s.rev}|${selected}|${days.length}`, () => {
      if (!days.length) return h('div.diaryv__empty', null, h('span', null, ''));
      return days.map((d) => {
        const p = parseDate(d.date);
        const on = d.date === selected;
        return h('button.diaryv__row', {
          type: 'button',
          class: on ? 'is-on' : '',
          'aria-pressed': String(on),
          onClick: () => { selected = d.date; render(); },
        },
          h('span.diaryv__date.t-num', null, `${p.year} 年 ${p.month} 月 ${p.day} 日`),
          h('span.diaryv__wd', null, p.weekday),
          h('span.diaryv__ep', { dataset: { level: epLevel(d.point?.ep) } }, d.point && d.point.ep !== 'euthymia' ? EP_ZH[d.point.ep] ?? d.point.ep : ''),
          h('span.diaryv__prev', null, d.texts[d.texts.length - 1] ?? ''),
          h('span.diaryv__count.t-num', null, d.texts.length > 1 ? `${d.texts.length} 条` : ''));
      });
    });

    memo(read, `${s.rev}|${selected}`, () => {
      const d = days.find((x) => x.date === selected);
      if (!d) {
        return h('div.diaryv__empty', null,
          h('span.diaryv__mark', { html: EMPTY_MARK, 'aria-hidden': 'true' }),
          h('p.diaryv__empty-title.t-kai', null, '日记本还是白的。'),
          h('p.diaryv__empty-sub', null, '每天夜里回到书房，这一天会自己落到纸上。')); 
      }
      const p = parseDate(d.date);
      const head: Child[] = [
        h('h3.diaryv__title', null, `${p.year} 年 ${p.month} 月 ${p.day} 日`),
        h('span.diaryv__title-wd', null, p.weekday),
      ];
      const mood: Child[] = d.point
        ? [
          h('span.diaryv__mood-k', null, '当天情绪'),
          h('b.t-num', null, fmtSigned(d.point.v)),
          h('span.diaryv__sep', null, '·'),
          h('span.diaryv__mood-k', null, '激活'),
          h('b.t-num', null, d.point.a.toFixed(2)),
          h('span.diaryv__sep', null, '·'),
          h('b.diaryv__mood-ep', { dataset: { level: epLevel(d.point.ep) } }, EP_ZH[d.point.ep] ?? d.point.ep),
        ]
        : [h('span.diaryv__mood-k', null, '这一天没有情绪记录。')];
      return [
        h('header.diaryv__head', null, h('div.diaryv__head-main', null, head), h('div.diaryv__mood', null, mood)),
        h('div.diaryv__texts', null, d.texts.map((t) => h('p.t-kai', null, t))),
      ];
    });
  }

  return { el, update: render };
}

export function DiaryRoom(): Component {
  const view = DiaryView();
  const el = h('div.diaryroom', null, view.el);
  return {
    el,
    update() {
      view.update();
    },
  };
}

/** 场景层弹窗里的日记：同一视图，外面套一层标题。 */
export function diaryModalBody(): HTMLElement {
  const view = DiaryView();
  const wrap = h('div.diaryv__modal', null, view.el);
  // 弹窗内容是异步挂载的：下一帧再首次渲染
  window.setTimeout(() => view.update(), 0);
  return wrap;
}

export const DIARY_ICON = icon('diary');
