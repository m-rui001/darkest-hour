// 结局画面：endings.current 非空且场景关闭后，全屏显示结局卡 + 关键数值回顾。
import type { State } from '../types';
import type { Component } from '../store';
import { store } from '../store';
import { h } from '../dom';
import { familyIndex, fmtSigned } from '../util/format';
import { modalActions } from '../scene/SceneModals';

/** 每个结局一张自己的底图：结局卡不该是黑底上孤零零一张纸。 */
const ENDING_BG: Record<string, string> = {
  election_defeat: 'chartwell_terrace',
  victory: 'london_rooftops',
  slice_survived: 'chequers_drawing',
  slice_lost: 'london_rooftops',
  slice_1941: 'moscow_kremlin',
  slice_1942: 'cairo',
  slice_1943: 'tehran',
  defeat: 'coventry_cathedral',
  ending_starvation: 'admiralty_map_room',
  unready: 'war_cabinet_room',
  black_dog: 'no10_bedroom',
  death: 'st_pauls',
  resigned: 'sussex_square',
  halifax_peace: 'whitehall',
  no_confidence: 'commons_chamber',
};

function recap(s: State): { k: string; v: string }[] {
  return [
    { k: '国家意志', v: String(Math.round(s.headline.national_will)) },
    { k: '政权资本', v: String(Math.round(s.headline.political_capital)) },
    { k: '情绪', v: `${s.mind.episode_zh} ${fmtSigned(s.mind.valence)}` },
    { k: '敏化', v: s.mind.kindling.toFixed(2) },
    { k: '认知', v: `${Math.round(s.mind.cognition * 100)}%` },
    { k: '家庭和睦', v: String(familyIndex(s)) },
  ];
}

export function EndingOverlay(): Component {
  const el = h('div.ending', { hidden: true, role: 'dialog', 'aria-modal': 'true', 'aria-label': '结局' });

  let builtFor = '';
  function render(): void {
    const s = store.state;
    const id = s?.endings.current || '';
    const show = !!s && !!id && !s.scene;
    el.hidden = !show;
    if (!show || !s) { builtFor = ''; return; }
    // 结局盖板只在内容真的变了才重建：每次状态刷新都重建会让入场动画反复重播、焦点被丢回页面顶部
    const sig = `${id}|${s.time.date}|${recap(s).map((r) => r.v).join(',')}`;
    if (sig === builtFor) return;
    builtFor = sig;
    const info = s.endings.list.find((e) => e.id === id);
    const title = info?.title || id;
    el.dataset.ending = id;
    el.textContent = '';
    el.append(
      h('div.ending__bg', { style: `background-image:url('/assets/backgrounds/${ENDING_BG[id] ?? 'london_rooftops'}.jpg')`, 'aria-hidden': 'true' }),
      h('div.ending__shade', { 'aria-hidden': 'true' }),
    );
    el.append(
      h('div.ending__card', null,
        h('span.ending__kicker.t-type', null, `${s.time.date} · 终局`),
        h('h1.ending__title', null, title),
        h('hr.brass-rule.ending__rule'),
        h('p.ending__sub.t-kai', null, '历史记下了这一天。'),
        h('dl.ending__recap', null,
          recap(s).map((r) => h('div.ending__stat', null, h('dt', null, r.k), h('dd.t-num', null, r.v)))),
        h('div.ending__acts', null,
          h('button.btn.btn--brass', {
            type: 'button',
            onClick: () => {
              void store.send({ cmd: 'restart' }).then(() => store.setUI({ title: true }));
            },
          }, '重新开始'),
          h('button.btn.btn--paper', {
            type: 'button',
            onClick: () => modalActions.openSave(),
          }, '读取存档'),
          h('button.btn', { type: 'button', onClick: () => store.setUI({ title: true }) }, '回到标题'))),
    );
    // 键盘用户：盖板一出现就把焦点交给第一个按钮
    window.requestAnimationFrame(() => el.querySelector<HTMLElement>('button')?.focus());
  }

  return { el, update: render };
}
