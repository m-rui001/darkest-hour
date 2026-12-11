// 界面偏好：缩放、专注模式、全屏。顶栏与设置弹窗共用。
const SCALE_KEY = 'dh.ui.scale';

export function applyScale(px: number): void {
  const v = Math.max(13, Math.min(22, px));
  document.documentElement.style.fontSize = `${v}px`;
  try { localStorage.setItem(SCALE_KEY, String(v)); } catch { /* 忽略 */ }
}

export function currentScale(): number {
  return parseFloat(document.documentElement.style.fontSize || '16') || 16;
}

export function restoreScale(): void {
  try {
    const sv = parseFloat(localStorage.getItem(SCALE_KEY) ?? '');
    if (Number.isFinite(sv)) applyScale(sv);
  } catch { /* 忽略 */ }
}

// ---- 文字与自动播放速度 ----
export type Pace = 'slow' | 'mid' | 'fast';
const PACE_KEY = 'dh.ui.pace';
export function getPace(): Pace {
  try {
    const v = localStorage.getItem(PACE_KEY);
    return v === 'slow' || v === 'fast' ? v : 'mid';
  } catch {
    return 'mid';
  }
}
export function setPace(p: Pace): void {
  try { localStorage.setItem(PACE_KEY, p); } catch { /* 忽略 */ }
}
/** 打字机每字毫秒数。 */
export function typeMs(): number {
  return getPace() === 'slow' ? 42 : getPace() === 'fast' ? 11 : 24;
}
/** 自动播放的停顿倍率。 */
export function paceMul(): number {
  return getPace() === 'slow' ? 1.7 : getPace() === 'fast' ? 0.55 : 1;
}

export function toggleFocusMode(): void {
  const on = document.documentElement.dataset.focus !== 'true';
  document.documentElement.dataset.focus = on ? 'true' : 'false';
}

export function toggleFullscreen(): void {
  // 独立窗口（WebView2）不支持 Fullscreen API：交给宿主窗口去切，这样才盖得住任务栏
  const wv = (window as unknown as { chrome?: { webview?: { postMessage(msg: string): void } } }).chrome?.webview;
  if (wv) { wv.postMessage('fullscreen'); return; }
  if (document.fullscreenElement) void document.exitFullscreen();
  else void document.documentElement.requestFullscreen?.().catch(() => undefined);
}
