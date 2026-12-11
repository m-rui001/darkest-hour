// 剧本行内标记 → 样式片段。语法见 docs/03 §7：*强调*、**加重**、[[词条|显示]]。
// 未知标记原样输出，绝不吞字。

export interface Run {
  text: string;
  em?: boolean;
  strong?: boolean;
  term?: string;
}

const PATTERN = /(\*\*[^*]+\*\*|\*[^*]+\*|\[\[[^\]|]+(?:\|[^\]]+)?\]\])/g;

export function parseRich(src: string): Run[] {
  const runs: Run[] = [];
  let last = 0;
  for (const m of src.matchAll(PATTERN)) {
    const idx = m.index ?? 0;
    if (idx > last) runs.push({ text: src.slice(last, idx) });
    const tok = m[0];
    if (tok.startsWith('**')) {
      runs.push({ text: tok.slice(2, -2), strong: true });
    } else if (tok.startsWith('[[')) {
      const body = tok.slice(2, -2);
      const bar = body.indexOf('|');
      if (bar >= 0) runs.push({ text: body.slice(bar + 1), term: body.slice(0, bar) });
      else runs.push({ text: body, term: body });
    } else {
      runs.push({ text: tok.slice(1, -1), em: true });
    }
    last = idx + tok.length;
  }
  if (last < src.length) runs.push({ text: src.slice(last) });
  return runs.length ? runs : [{ text: src }];
}

export function plainText(src: string): string {
  return parseRich(src).map((r) => r.text).join('');
}

export function runLength(runs: Run[]): number {
  return runs.reduce((n, r) => n + r.text.length, 0);
}

/** 打字机停顿权重：句末标点停得久一些。 */
export function pauseAfter(ch: string): number {
  if ('。！？…—'.includes(ch)) return 9;
  if ('，、；：'.includes(ch)) return 4;
  if ('”’」』）'.includes(ch)) return 3;
  return 0;
}
