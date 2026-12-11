// 打字机：逐字揭示文本，支持富文本片段（强调/加重/词条），可随时补完。
import { pauseAfter } from '../util/richtext';
import { audio } from '../audio/engine';

export interface TypeItem {
  /** 文本写入的目标元素（每个样式片段一个） */
  el: HTMLElement;
  text: string;
}

export interface TypewriterOptions {
  /** 每字毫秒数 */
  msPerChar?: number;
  /** 每 tick 揭示字数（快进时用） */
  chunk?: number;
  onDone?: () => void;
  onChar?: (ch: string) => void;
}

export class Typewriter {
  private items: TypeItem[];
  private i = 0;
  private timer: number | null = null;
  private finished = false;
  private stopped = false;
  private readonly ms: number;
  private chunk: number;
  private readonly onDone?: () => void;
  private readonly onChar?: (ch: string) => void;

  constructor(items: TypeItem[], opts: TypewriterOptions = {}) {
    this.items = items.filter((it) => it.text.length > 0);
    this.ms = opts.msPerChar ?? 26;
    this.chunk = opts.chunk ?? 1;
    this.onDone = opts.onDone;
    this.onChar = opts.onChar;
    for (const it of this.items) it.el.textContent = '';
  }

  get done(): boolean {
    return this.finished;
  }

  /** 重新开始（换页）。 */
  start(): void {
    this.stop();
    this.stopped = false;
    this.finished = false;
    this.i = 0;
    for (const it of this.items) {
      it.el.textContent = '';
      it.el.parentElement?.classList.remove('is-typing');
    }
    if (!this.items.length) {
      this.finish();
      return;
    }
    this.timer = window.setTimeout(this.tick, 120);
  }

  /** 立即补完当前页。 */
  finish(): void {
    if (this.finished) return;
    this.clearTimer();
    for (const it of this.items) {
      it.el.textContent = it.text;
      it.el.parentElement?.classList.add('is-typing');   // 对白段的「」等正文出来再显示
    }
    this.finished = true;
    this.onDone?.();
  }

  /** 切换快进：每 tick 多揭示几个字。 */
  setChunk(n: number): void {
    this.chunk = Math.max(1, n);
  }

  stop(): void {
    this.stopped = true;
    this.clearTimer();
  }

  private clearTimer(): void {
    if (this.timer !== null) {
      window.clearTimeout(this.timer);
      this.timer = null;
    }
  }

  private tick = (): void => {
    if (this.stopped || this.finished) return;
    let last = '';
    for (let n = 0; n < this.chunk && this.i < this.items.length; n++) {
      const it = this.items[this.i];
      if (!it) break;
      const next = it.text.slice(0, Math.min(it.text.length, it.el.textContent.length + 1));
      it.el.textContent = next;
      if (next.length === 1) it.el.parentElement?.classList.add('is-typing');
      last = next[next.length - 1] ?? last;
      if (next.length >= it.text.length) this.i++;
    }
    this.onChar?.(last);
    if (last && !/\s/.test(last)) audio.type();
    if (this.i >= this.items.length) {
      this.finish();
      return;
    }
    this.timer = window.setTimeout(this.tick, this.ms + pauseAfter(last) * this.ms);
  };
}
