// 场景分页。契约 §5 只给了扁平的 blocks 与 step/steps，没有页边界。
// 本文件定义前端的分页规则（后端若改为直接给页数组，只需替换此函数）：
//   · 连续旁白累积为一页，超过 MAX_CHARS 换页；
//   · 对白、舞台提示各自独立成页。
import type { SceneBlock } from '../types';
import { plainText } from '../util/richtext';

export interface Page {
  blocks: SceneBlock[];
}

/** 22px 界面缩放下仍能完整放进文本框的保守估算。 */
export const CHARS_PER_LINE = 34;
export const MAX_LINES = 4;
const MAX_CHARS = CHARS_PER_LINE * MAX_LINES;

const visibleLength = (text: string): number => Array.from(plainText(text)).length;

function splitPlain(text: string, maxChars: number): string[] {
  const chars = Array.from(text);
  if (chars.length <= maxChars) return [text];
  const out: string[] = [];
  for (let start = 0; start < chars.length;) {
    const hardEnd = Math.min(chars.length, start + maxChars);
    let cut = hardEnd;
    for (let i = hardEnd - 1; i >= start + Math.floor(maxChars * 0.45); i--) {
      if ('。！？；：，、,.!?;:'.includes(chars[i])) { cut = i + 1; break; }
    }
    out.push(chars.slice(start, cut).join(''));
    start = cut;
  }
  return out;
}

/** 按可见字数切长段；行内富文本标记保持完整，不把 ** / [[ ]] 从中间劈开。 */
function splitSource(source: string, maxChars: number): string[] {
  if (visibleLength(source) <= maxChars) return [source];
  const token = /(\*\*[^*]+\*\*|\*[^*]+\*|\[\[[^\]|]+(?:\|[^\]]+)?\]\])/g;
  const parts: string[] = [];
  let last = 0;
  for (const match of source.matchAll(token)) {
    const index = match.index ?? 0;
    if (index > last) parts.push(...splitPlain(source.slice(last, index), maxChars));
    parts.push(match[0]);
    last = index + match[0].length;
  }
  if (last < source.length) parts.push(...splitPlain(source.slice(last), maxChars));

  const out: string[] = [];
  let current = '';
  let count = 0;
  for (const part of parts) {
    const length = visibleLength(part);
    if (current && count + length > maxChars) {
      out.push(current);
      current = '';
      count = 0;
    }
    current += part;
    count += length;
  }
  if (current) out.push(current);
  return out.length ? out : [source];
}

function splitBlock(block: SceneBlock): SceneBlock[] {
  const maxChars = MAX_CHARS - 4;
  return splitSource(block.text, maxChars).map((text, index) => ({
    ...block,
    text,
    continuation: index > 0,
  }));
}

const speakerKey = (block: SceneBlock): string => block.speaker || block.name || '';

export function paginate(blocks: SceneBlock[]): Page[] {
  const pages: Page[] = [];
  let cur: SceneBlock[] = [];
  let len = 0;

  const flush = (): void => {
    if (cur.length) pages.push({ blocks: cur });
    cur = [];
    len = 0;
  };

  for (const b of blocks.flatMap(splitBlock)) {
    if (b.type === 'narration') {
      if (len + visibleLength(b.text) > MAX_CHARS) flush();
      cur.push(b);
      len += visibleLength(b.text);
    } else {
      flush();
      pages.push({ blocks: [b] });
    }
  }
  flush();
  return pages.length ? pages : [{ blocks: [] }];
}

/**
 * 把后端给的一页再切成几屏：后端只在脚本写了 @page 的地方分页，一页可能有两三百字、十来段。
 * 这里按保守行数贪心分屏；同一屏绝不混入第二个说话人，长段落拆成不破富文本的续块。
 */
export function splitForFit(blocks: SceneBlock[]): Page[] {
  const linesOf = (b: SceneBlock): number => Math.max(1, Math.ceil((visibleLength(b.text) + 2) / CHARS_PER_LINE));
  const pages: Page[] = [];
  let cur: SceneBlock[] = [];
  let lines = 0;
  let pageSpeaker: string | null = null;
  const flush = (): void => {
    if (cur.length) pages.push({ blocks: cur });
    cur = [];
    lines = 0;
    pageSpeaker = null;
  };

  for (const b of blocks.flatMap(splitBlock)) {
    const speaker = b.type === 'dialogue' ? speakerKey(b) : null;
    // 当前屏已有对白且说话人变化：强制换屏，顶部名牌永远只对应一个人。
    if (speaker !== null && pageSpeaker !== null && speaker !== pageSpeaker) flush();
    const n = linesOf(b);
    if (cur.length && lines + n > MAX_LINES) flush();
    cur.push(b);
    lines += n;
    if (speaker !== null) pageSpeaker = speaker;
  }
  flush();
  return pages.length ? pages : [{ blocks: [] }];
}

/** 当前页的说话人（对白块才有）。 */
export function speakerOf(page: Page): { id: string; name: string } | null {
  for (const b of page.blocks) {
    const id = b.type === 'dialogue' ? speakerKey(b) : '';
    if (id) return { id, name: b.name ?? b.speaker ?? id };
  }
  return null;
}
