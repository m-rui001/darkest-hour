// 文本框：打字机 + 旁白 / 对白 / 舞台提示三种排版 + 说话人名牌 + 翻页提示。
import type { SceneBlock } from '../types';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { parseRich } from '../util/richtext';
import { Typewriter, type TypeItem } from './Typewriter';
import { typeMs } from '../shell/uiPrefs';

export type ContinueState = 'hidden' | 'more' | 'end';

export interface TextBox {
  el: HTMLElement;
  show(blocks: SceneBlock[], opts: { fast?: boolean; onDone?: () => void }): Typewriter;
  finish(): void;
  setSpeaker(name: string | null): void;
  setContinue(state: ContinueState): void;
  setProgress(index: number, total: number): void;
  onAdvance(fn: () => void): void;
}

function appendRuns(block: SceneBlock, p: HTMLElement): TypeItem[] {
  const items: TypeItem[] = [];
  for (const run of parseRich(block.text)) {
    const cls = [run.em ? 'tx__em' : '', run.strong ? 'tx__strong' : '', run.term ? 'tx__term' : ''].filter(Boolean).join(' ');
    const span = h('span', { class: cls || undefined, title: run.term ? `词条：${run.term}` : undefined });
    p.appendChild(span);
    items.push({ el: span, text: run.text });
  }
  return items;
}

function paragraph(block: SceneBlock): { p: HTMLElement; items: TypeItem[] } {
  const p = h(`p.tx.tx--${block.type}`);
  return { p, items: appendRuns(block, p) };
}

export function TextBox(): TextBox {
  const nameplate = h('div.tbox__nameplate', { hidden: true }, h('span.tbox__speaker.t-kai'));
  const body = h('div.tbox__body');
  const progress = h('span.tbox__progress.t-type');
  const next = h('span.tbox__next', null, h('span.tbox__next-text', null, '继续'), h('span.tbox__next-icon', null, icon('arrow')));
  // 操作提示只显示头几次，之后不再占地方
  const hint = h('span.tbox__hint.t-type', null, '空格 / 回车');
  try {
    if (Number(localStorage.getItem('dh.ui.reads') ?? 0) > 6) hint.hidden = true;
    localStorage.setItem('dh.ui.reads', String(Number(localStorage.getItem('dh.ui.reads') ?? 0) + 1));
  } catch { /* 忽略 */ }
  const el = h(
    'div.tbox.textbox',
    { role: 'dialog', 'aria-live': 'polite' },
    nameplate,
    body,
    h('div.tbox__foot', null, progress, hint, next),
  );

  let tw: Typewriter | null = null;
  let advance: () => void = () => {};
  let current: TypeItem[] = [];

  /**
   * 这一页放不下就等比缩小字号（界面放大到最大、窗口很矮时也不截字）。
   * 用一份隐藏副本按全文排版量高度，不打断正在进行的打字。
   */
  function fit(): void {
    const probe = body.cloneNode(true) as HTMLElement;
    probe.style.cssText = 'position:absolute;left:0;right:0;top:0;visibility:hidden;pointer-events:none;';
    const spans = probe.querySelectorAll('span');
    current.forEach((it, i) => {
      const sp = spans[i];
      if (sp) sp.textContent = it.text;
    });
    body.appendChild(probe);
    // 可用高度按"文本框涨到上限时"算：文本框高度是跟着内容走的，若按当前高度缩，会一轮轮越缩越小
    const chrome = el.offsetHeight - body.offsetHeight;
    const maxH = parseFloat(getComputedStyle(el).maxHeight);
    const avail = Math.max(60, (Number.isFinite(maxH) ? maxH : el.offsetHeight) - chrome);
    let k = 1;
    for (let pass = 0; pass < 4; pass++) {
      body.style.setProperty('--tx-scale', k.toFixed(3));   // 副本继承这个值：量到的就是缩放后的高度
      const need = probe.scrollHeight;
      if (avail <= 0 || need <= avail) break;
      k = Math.max(0.55, k * (avail / need) * 0.985);
    }
    probe.remove();
    if (avail <= 0 || k >= 0.999) body.style.removeProperty('--tx-scale');
  }
  // 字体加载完、窗口尺寸变了，都要重新量一次
  void document.fonts?.ready.then(() => fit());
  new ResizeObserver(() => fit()).observe(body);
  // 文本框的实际高度告诉场景层：肖像卡站在文本框上沿，不会被它挡住
  new ResizeObserver(() => el.parentElement?.style.setProperty('--tbox-h', `${el.offsetHeight}px`)).observe(el);

  el.addEventListener('click', (ev) => {
    if ((ev.target as HTMLElement).closest('button')) return;
    advance();
  });

  return {
    el,
    show(blocks, opts) {
      tw?.stop();
      body.textContent = '';
      const items: TypeItem[] = [];
      let lastParagraph: HTMLElement | null = null;
      for (const b of blocks) {
        if (b.continuation && lastParagraph) {
          items.push(...appendRuns(b, lastParagraph));
          continue;
        }
        const { p, items: its } = paragraph(b);
        body.appendChild(p);
        lastParagraph = p;
        items.push(...its);
      }
      if (!blocks.length) {
        const { p, items: its } = paragraph({ type: 'direction', text: '（无正文）' });
        body.appendChild(p);
        items.push(...its);
      }
      current = items;
      fit();
      for (const it of items) it.el.textContent = '';
      tw = new Typewriter(items, { msPerChar: typeMs(), chunk: opts.fast ? 8 : 1, onDone: opts.onDone });
      tw.start();
      return tw;
    },
    finish() {
      tw?.finish();
    },
    setSpeaker(name) {
      nameplate.hidden = !name;
      if (name) (nameplate.firstElementChild as HTMLElement).textContent = name;
      el.classList.toggle('has-speaker', !!name);
    },
    setContinue(state) {
      el.dataset.continue = state;
      next.classList.toggle('is-hidden', state === 'hidden');
      (next.firstElementChild as HTMLElement).textContent = state === 'end' ? '合上文件' : '继续';
    },
    setProgress(index, total) {
      progress.textContent = `${index + 1} / ${total}`;
    },
    onAdvance(fn) {
      advance = fn;
    },
  };
}
