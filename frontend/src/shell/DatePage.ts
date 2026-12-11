// 日期页：撕页日历 + 迷你怀表 + 日内四段进度点。
// 每次推进：日期页轻轻一翻（日期 / 阶段都算）、怀表走针、进度点前移。
// 动效全部走 CSS 动画与 transition，根元素 data-motion="reduced" 时由全局规则关掉。
import type { Phase } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { PHASES, PHASE_HOUR, PHASE_SHORT, PHASE_TIME, PHASE_ZH, parseDate } from '../util/format';

const SVG_NS = 'http://www.w3.org/2000/svg';

/** 迷你怀表：表盘一次画好，之后只改两根针的旋转角度（这样才能走针而不是重画）。 */
function makeWatch(): { el: SVGSVGElement; set(hour: number): void } {
  const el = document.createElementNS(SVG_NS, 'svg');
  el.setAttribute('viewBox', '0 0 48 50');
  el.setAttribute('class', 'datepage__watch');
  el.setAttribute('aria-hidden', 'true');
  let ticks = '';
  for (let i = 0; i < 12; i++) {
    const a = (i / 12) * Math.PI * 2;
    const r0 = i % 3 === 0 ? 12.5 : 14;
    const x1 = 24 + Math.sin(a) * r0, y1 = 27 - Math.cos(a) * r0;
    const x2 = 24 + Math.sin(a) * 15.5, y2 = 27 - Math.cos(a) * 15.5;
    ticks += `<line x1="${x1.toFixed(2)}" y1="${y1.toFixed(2)}" x2="${x2.toFixed(2)}" y2="${y2.toFixed(2)}" stroke="#1a1714" stroke-width="${i % 3 === 0 ? 1.1 : 0.6}"/>`;
  }
  el.innerHTML =
    '<rect x="21" y="1.5" width="6" height="6" rx="1.2" fill="#b08d3e" stroke="#1a1714" stroke-width="0.6"/>' +
    '<circle cx="24" cy="27" r="20" fill="#b08d3e" stroke="#1a1714" stroke-width="0.8"/>' +
    '<circle cx="24" cy="27" r="17.2" fill="#efe6d2" stroke="#1a1714" stroke-width="0.7"/>' +
    ticks +
    '<g class="watch__h"><line x1="24" y1="27" x2="24" y2="17" stroke="#1a1714" stroke-width="2.2" stroke-linecap="round"/></g>' +
    '<g class="watch__m"><line x1="24" y1="27" x2="24" y2="12.5" stroke="#8c1c13" stroke-width="1.4" stroke-linecap="round"/></g>' +
    '<circle cx="24" cy="27" r="1.9" fill="#1a1714"/>';
  const hourHand = el.querySelector<SVGGElement>('.watch__h');
  const minHand = el.querySelector<SVGGElement>('.watch__m');
  let last = -1;
  return {
    el,
    set(hour: number) {
      if (hour === last) return;
      last = hour;
      const hAng = ((hour % 12) / 12) * 360;
      const mAng = (hour % 1) * 360;
      hourHand?.style.setProperty('transform', `rotate(${hAng.toFixed(1)}deg)`);
      minHand?.style.setProperty('transform', `rotate(${mAng.toFixed(1)}deg)`);
    },
  };
}

export function DatePage(): Component {
  const band = h('div.datepage__band', null, h('span.datepage__year.t-type'), h('span.datepage__month'));
  const day = h('div.datepage__day.t-num');
  const weekday = h('div.datepage__weekday.t-kai');
  const time = h('div.datepage__time.t-type');
  const phase = h('div.datepage__phase');
  const dots = h('div.datepage__dots', { role: 'list', 'aria-label': '日内四段进度' });
  const watch = makeWatch();
  const body = h(
    'div.datepage__body',
    null,
    day,
    h('div.datepage__meta', null, weekday, h('div.datepage__row', null, time, phase)),
    h('div.datepage__watchwrap', { title: '怀表：这一段的钟点' }, watch.el),
  );
  const el = h('div.datepage.paper', { title: '日期页' }, band, body, dots);
  let lastKey = '';

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const t = s.time;
      const p = parseDate(t.date);
      const hard = s.game.difficulty === 'hard';
      memo(band, `${p.year}|${p.month}|${hard ? 1 : 0}`, () => [
        h('span.datepage__year.t-type', null, `${p.year} 年`),
        hard ? h('span.datepage__diff', { title: '至暗绝境：德军攻势与情绪起伏全面加重' }, '绝境') : null,
        h('span.datepage__month', null, p.monthZh),
      ]);
      memo(day, String(p.day), () => h('span', null, String(p.day)));
      memo(weekday, t.weekday, () => h('span', null, t.weekday));
      memo(time, t.time, () => h('span', null, t.time));
      memo(phase, t.phase, () => h('span', null, PHASE_ZH[t.phase]));
      watch.set(s.phase_clock?.hour ?? PHASE_HOUR[t.phase]);

      const idx = PHASES.indexOf(t.phase);
      memo(dots, t.phase, () =>
        PHASES.map((ph: Phase, i: number) =>
          h(
            'span.datepage__dot',
            {
              class: i === idx ? 'is-now' : i < idx ? 'is-done' : '',
              role: 'listitem',
              title: `${PHASE_SHORT[ph]} ${PHASE_TIME[ph]}`,
            },
            h('b', null, PHASE_SHORT[ph]),
            h('i.t-num', null, PHASE_TIME[ph]),
          )),
      );
      el.dataset.phase = t.phase;

      // 翻页微动效：日期或阶段变了就抖一下（首帧不抖）
      const key = `${t.date}|${t.phase}`;
      if (key !== lastKey) {
        const first = lastKey === '';
        lastKey = key;
        if (!first) {
          el.classList.remove('is-flip');
          void el.offsetWidth;
          el.classList.add('is-flip');
        }
      }
    },
  };
}