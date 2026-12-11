// 应用外壳：顶栏 + 今日待办 + 房间 + 红盒子 + toast + 场景层。
import type { Component } from '../store';
import { store, isPrologue } from '../store';
import { h } from '../dom';
import { TopBar } from './TopBar';
import { RoomHost } from './RoomHost';
import { RedBox } from './RedBox';
import { AgendaBar } from './AgendaBar';
import { DailyBulletin } from './DailyBulletin';
import { PhaseBrief } from './PhaseBrief';
import { Toasts } from './Toasts';
import { SceneLayer } from '../scene/SceneLayer';
import { EndingOverlay } from './EndingOverlay';
import { TitleScreen } from './TitleScreen';

export function App(root: HTMLElement): Component {
  const topbar = TopBar();
  const room = RoomHost();
  const redbox = RedBox();
  const agenda = AgendaBar();
  const bulletin = DailyBulletin();
  const brief = PhaseBrief();
  const toasts = Toasts();
  const scene = SceneLayer();
  const ending = EndingOverlay();
  const title = TitleScreen();

  const boot = h(
    'div.boot',
    null,
    h(
      'div.boot__card',
      null,
      h('h1.boot__title', null, '至暗时刻'),
      h('p.boot__sub', null, 'The Black Dog'),
      h('hr.boot__rule.brass-rule'),
      h('p.boot__note.t-type', { 'data-role': 'note' }, '正在接通唐宁街……'),
      h('p.boot__err.t-kai', { 'data-role': 'err', hidden: true }),
    ),
  );

  const shell = h(
    'div.shell',
    { hidden: true },
    topbar.el,
    agenda.el,
    brief.el,
    h('div.shell__main', null, room.el, redbox.el),
    // 四时段环境光影：四层叠在一起，靠 data-phase 切透明度（渐变不能平滑过渡，透明度可以）
    h('div.ambience', { 'aria-hidden': 'true' },
      h('i.ambience__l.ambience__l--morning'),
      h('i.ambience__l.ambience__l--day'),
      h('i.ambience__l.ambience__l--evening'),
      h('i.ambience__l.ambience__l--night')),
    h('div.lens', { 'aria-hidden': 'true' }),
  );

  root.append(shell, bulletin.el, toasts.el, scene.el, ending.el, title.el, boot);

  function update(): void {
    const ready = store.ui.booted && !!store.state;
    boot.hidden = ready;
    shell.hidden = !ready;
    if (!ready) {
      const note = boot.querySelector<HTMLElement>('[data-role="note"]');
      const err = boot.querySelector<HTMLElement>('[data-role="err"]');
      if (note) note.textContent = store.ui.error ? '启动失败' : '正在接通唐宁街……';
      if (err) {
        err.hidden = !store.ui.error;
        err.textContent = store.ui.error ?? '';
      }
      return;
    }
    topbar.update();
    room.update();
    redbox.update();
    agenda.update();
    brief.update();
    bulletin.update();
    toasts.update();
    scene.update();
    ending.update();
    title.update();
    // 标题画面开着时把下层游戏界面整体藏起来：既断掉“下层 UI 透过标题画面渗上来”，
    // 也省掉整屏重绘。visibility 而不是 display —— 布局尺寸不变，弹窗（读档 / 设置）照常能开。
    const titleOn = store.ui.title && !!store.state;
    if (document.documentElement.dataset.title !== String(titleOn)) {
      document.documentElement.dataset.title = String(titleOn);
    }
    shell.dataset.room = store.ui.room;
    agenda.el.hidden = isPrologue(store.state);
    brief.el.hidden = isPrologue(store.state);
  }

  store.subscribe(update);
  update();
  return { el: shell, update };
}
