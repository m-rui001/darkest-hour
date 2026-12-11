// 场景层（galgame 浮层）：全屏背景 + 肖像卡 + 文本框 + 选项 + 快捷菜单。
// 场景内容完全来自 state.scene（契约 §5）；分页是前端视图状态，见 paginate.ts。
import type { Scene, SceneOption } from '../types';
import { audio } from '../audio/engine';
import type { Component } from '../store';
import { store } from '../store';
import { h } from '../dom';
import { Backdrop, type Backdrop as BackdropHandle } from './Backdrop';
import { PortraitCard, ScenePlate, fallbackNote, type PortraitCard as PortraitCardHandle } from './PortraitCard';
import { TextBox, type TextBox as TextBoxHandle } from './TextBox';
import { ChoiceList, type ChoiceList as ChoiceListHandle } from './ChoiceList';
import { QuickMenu, type QuickMenu as QuickMenuHandle } from './QuickMenu';
import { SceneModals, closeTopModal, isModalOpen, type SceneModals as Modals } from './SceneModals';
import { splitForFit, speakerOf, type Page } from './paginate';
import type { Typewriter } from './Typewriter';
import { backlogPush } from './backlog';
import { paceMul } from '../shell/uiPrefs';

const AUTO_BASE_MS = 900;
const AUTO_PER_CHAR_MS = 42;
const SKIP_TICK_MS = 110;

export function SceneLayer(): Component {
  const el = h('div.scene', { hidden: true, 'aria-hidden': 'true' });
  // 弹窗挂在 body 下的独立容器里：场景层隐藏时（没有场景打开）外壳按钮也要能打开弹窗
  const modalHost = h('div.modal-host');
  document.body.append(modalHost);
  const modals: Modals = SceneModals(modalHost);

  let scene: Scene | null = null;
  let subs: Page[] = [];   // 后端一页在前端切成的几屏
  let subIdx = 0;
  let lastStep = -1;
  let tw: Typewriter | null = null;
  let auto = false;
  let skip = false;
  let ctrlSkip = false;
  let autoTimer: number | null = null;
  let skipTimer: number | null = null;
  let busy = false;   // 等待后端翻页
  let cgView = false; // H 键切换纯享画面：隐藏全部文字与界面，只保留背景 / CG；再按一次或点一下画面恢复
  const setCgView = (on: boolean): void => {
    cgView = on;
    el.classList.toggle('is-cgview', on);
  };
  // 巡检/自动化用：立即补完当前屏的打字机（不推进），并暴露"是否还在打字"
  (window as unknown as { __dhScene?: unknown }).__dhScene = {
    finish: () => tw?.finish(),
    typing: () => !!tw && !tw.done,
  };
  let loggedKey = '';   // 已经记进回顾的页

  let backdrop: BackdropHandle | null = null;
  let cards: PortraitCardHandle[] = [];
  let textbox: TextBoxHandle | null = null;
  let choices: ChoiceListHandle | null = null;
  let quick: QuickMenuHandle | null = null;

  // ---- 计时器 ----
  function clearTimers(): void {
    if (autoTimer !== null) window.clearTimeout(autoTimer);
    if (skipTimer !== null) window.clearTimeout(skipTimer);
    autoTimer = null;
    skipTimer = null;
  }

  const isLast = (): boolean => !!scene && scene.step + 1 >= scene.steps;
  const atChoices = (): boolean => isLast() && !!scene && scene.options.length > 0 && subIdx + 1 >= subs.length;
  const skipping = (): boolean => skip || ctrlSkip;

  // ---- 挂载 / 卸载 ----
  function mount(s: Scene): void {
    scene = s;
    subs = splitForFit(s.blocks);
    subIdx = 0;
    lastStep = s.step;
    backlogPush({ kind: 'scene', text: `${s.date} · ${s.title}` });
    busy = false;
    auto = false;
    skip = false;
    ctrlSkip = false;

    // 有插画（CG）时背景换成插画，肖像卡收起：galgame 的关键画面
    const hasIllust = !!s.illust;
    backdrop = Backdrop(hasIllust ? `../illust/${s.illust}` : s.cg);
    el.classList.toggle('has-illust', hasIllust);
    cards = hasIllust ? [] : s.cast.map((c, i) => PortraitCard(c, i));
    textbox = TextBox();
    choices = ChoiceList();
    quick = QuickMenu({
      onAuto: () => setAuto(!auto),
      onSkip: () => setSkip(!skip),
      onSkipScene: () => void store.send({ cmd: 'skip_scene' }),
      onBacklog: () => modals.openBacklog(),
      onDiary: () => modals.openDiary(),
      onSave: () => modals.openSave(),
      onSettings: () => modals.openSettings(),
    });
    quick.setSkippable(s.can_skip);

    const castLayer = h('div.scene__cast', null, cards.map((c) => c.el));
    const clickCatch = h('div.scene__catch', {
      onClick: () => {
        if (cgView) { setCgView(false); return; }
        advance();
      },
    });
    setCgView(false);

    el.textContent = '';
    el.append(
      backdrop.el,
      clickCatch,
      fallbackNote(s.cg),
      ScenePlate(s.title, s.place_zh || s.place, s.date, s.level),
      castLayer,
      choices.el,
      textbox.el,
      quick.el,
    );
    textbox.onAdvance(advance);

    el.hidden = false;
    el.setAttribute('aria-hidden', 'false');
    el.dataset.kind = s.kind;
    el.dataset.level = s.level;
    el.dataset.choices = 'false';
    el.classList.remove('is-leaving');
    // 触发入场动画
    void el.offsetWidth;
    el.classList.add('is-open');
    renderPage();
  }

  function unmount(): void {
    clearTimers();
    tw?.stop();
    tw = null;
    scene = null;
    cards = [];
    el.classList.remove('is-open');
    el.classList.add('is-leaving');
    el.setAttribute('aria-hidden', 'true');
    window.setTimeout(() => {
      if (scene) return;
      el.hidden = true;
      el.textContent = '';
      backdrop = null;
      textbox = null;
      choices = null;
      quick = null;
    }, 420);
  }

  // ---- 翻页 ----
  function renderPage(): void {
    if (!scene || !textbox || !choices) return;
    clearTimers();
    const page = subs[subIdx] ?? { blocks: [] };
    const sp = speakerOf(page);

    textbox.setSpeaker(sp ? sp.name : null);
    textbox.setProgress(subIdx, subs.length);
    textbox.setContinue('hidden');
    for (const c of cards) {
      c.setSpeaking(!!sp && c.id === sp.id);
      c.setDimmed(!!sp && c.id !== sp.id);
    }

    el.dataset.choices = atChoices() ? 'true' : 'false';
    if (atChoices()) {
      choices.show(scene.options, (o) => void choose(o));
      el.style.setProperty('--choices-h', `${choices.el.offsetHeight}px`);
      if (auto) setAuto(false);
      if (skip) setSkip(false);
    } else {
      choices.hide();
      el.style.removeProperty('--choices-h');
    }

    const chars = page.blocks.reduce((n, b) => n + b.text.length, 0);
    const key = `${scene.id}|${scene.step}|${subIdx}`;
    if (key !== loggedKey) {
      loggedKey = key;
      for (const b of page.blocks) backlogPush({ kind: 'line', who: b.name || undefined, text: b.text });
    }
    el.dataset.typing = 'true';
    tw = textbox.show(page.blocks, {
      fast: skipping(),
      onDone: () => {
        el.dataset.typing = 'false';
        textbox?.setContinue(atChoices() ? 'hidden' : isLast() ? 'end' : 'more');
        scheduleAuto(chars);
      },
    });
    if (skipping()) startSkipLoop();
  }

  function advance(): void {
    if (!scene || isModalOpen() || busy) return;
    if (tw && !tw.done) {
      tw.finish();
      return;
    }
    audio.page();
    if (subIdx + 1 < subs.length) {
      // 同一页里的下一屏：不用问后端
      subIdx++;
      renderPage();
      return;
    }
    if (!isLast()) {
      busy = true;
      void store.send({ cmd: 'next' });
      return;
    }
    if (atChoices()) {
      choices?.nudge();
      return;
    }
    // 末页且无选项：合上文件
    busy = true;
    void store.send({ cmd: 'next' });
  }

  async function choose(o: SceneOption): Promise<void> {
    if (!scene) return;
    if (o.locked) {
      store.pushToast(o.lock_reason || '该选项不可选', 'error');
      return;
    }
    clearTimers();
    setAuto(false);
    setSkip(false);
    audio.stamp();
    backlogPush({ kind: 'choice', text: o.label });
    await store.send({ cmd: 'choose', scene: scene.id, option: o.id });
  }

  // ---- 自动 / 快进 ----
  function scheduleAuto(chars: number): void {
    if (autoTimer !== null) window.clearTimeout(autoTimer);
    autoTimer = null;
    if (!auto || atChoices() || skipping()) return;
    autoTimer = window.setTimeout(() => {
      autoTimer = null;
      advance();
    }, (AUTO_BASE_MS + chars * AUTO_PER_CHAR_MS) * paceMul());
  }

  function startSkipLoop(): void {
    if (skipTimer !== null) return;
    skipTimer = window.setInterval(() => {
      if (!scene || isModalOpen()) return;
      if (atChoices()) {
        setSkip(false);
        return;
      }
      advance();
    }, SKIP_TICK_MS);
  }

  function stopSkipLoop(): void {
    if (skipTimer !== null) window.clearInterval(skipTimer);
    skipTimer = null;
  }

  function setAuto(on: boolean): void {
    auto = on;
    quick?.setAuto(on);
    if (on) {
      setSkip(false);
      if (tw?.done) scheduleAuto(0);
    } else if (autoTimer !== null) {
      window.clearTimeout(autoTimer);
      autoTimer = null;
    }
  }

  function setSkip(on: boolean): void {
    skip = on;
    quick?.setSkip(on || ctrlSkip);
    if (on) {
      setAuto(false);
      tw?.setChunk(8);
      startSkipLoop();
    } else if (!ctrlSkip) {
      stopSkipLoop();
      tw?.setChunk(1);
    }
  }

  function setCtrlSkip(on: boolean): void {
    ctrlSkip = on;
    quick?.setSkip(skip || on);
    if (on) {
      tw?.setChunk(8);
      startSkipLoop();
    } else if (!skip) {
      stopSkipLoop();
      tw?.setChunk(1);
    }
  }

  // ---- 键盘 ----
  window.addEventListener('keydown', (ev) => {
    if (isModalOpen()) {
      if (ev.key === 'Escape') {
        ev.preventDefault();
        closeTopModal();
      }
      return;
    }
    // D / S / O 全局可用：没有场景打开时也能开日记、存档、设置
    const k = ev.key.length === 1 ? ev.key.toLowerCase() : '';
    if (k === 'd' || k === 's' || k === 'o' || k === 'l') {
      if (k === 'd') modals.openDiary();
      else if (k === 's') modals.openSave();
      else if (k === 'l') modals.openBacklog();
      else modals.openSettings();
      return;
    }
    if (!scene) return;
    if (ev.key === ' ' || ev.key === 'Enter' || ev.key === 'ArrowRight') {
      ev.preventDefault();
      advance();
    } else if (/^[1-9]$/.test(ev.key)) {
      if (atChoices()) {
        ev.preventDefault();
        choices?.pick(Number(ev.key) - 1);
      }
    } else if (ev.key === 'a' || ev.key === 'A') {
      setAuto(!auto);
    } else if (ev.key === 'h' || ev.key === 'H') {
      // 纯享画面：只看背景与插画。空格 / 回车留给翻页——提示里写的就是这两个键。
      setCgView(!cgView);
    } else if (ev.key === 'Control') {
      setCtrlSkip(true);
    } else if (ev.key === 'Escape' && scene.can_skip) {
      void store.send({ cmd: 'skip_scene' });
    }
  });
  window.addEventListener('keyup', (ev) => {
    if (ev.key === 'Control') setCtrlSkip(false);
  });
  window.addEventListener('blur', () => setCtrlSkip(false));

  return {
    el,
    update() {
      const s = store.state?.scene ?? null;
      // 标题画面开着时先不演：等玩家点了"新游戏"再开始打字、配乐
      if (!s || store.ui.title) {
        if (scene) unmount();
        return;
      }
      if (!scene || scene.id !== s.id) {
        mount(s);
        return;
      }
      // 后端推进了 step：换页
      if (s.step !== lastStep) {
        lastStep = s.step;
        scene = s;
        subs = splitForFit(s.blocks);
        subIdx = 0;
        busy = false;
        renderPage();
      }
    },
  };
}
