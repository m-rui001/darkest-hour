// 对话回顾：把最近读过的台词与做过的决定记下来，随时翻回去看。
export interface BacklogEntry {
  kind: 'scene' | 'line' | 'choice';
  who?: string;
  text: string;
}

const MAX = 200;
const entries: BacklogEntry[] = [];

export function backlogPush(e: BacklogEntry): void {
  entries.push(e);
  if (entries.length > MAX) entries.splice(0, entries.length - MAX);
}

export function backlogList(): BacklogEntry[] {
  return entries;
}

export function backlogClear(): void {
  entries.length = 0;
}
