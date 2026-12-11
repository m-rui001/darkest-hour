// 后端接口封装。契约见 docs/03 §4–§6 与 docs/20（重设计契约）。
// 规则：永远先尝试真实后端；失败（或 ?mock=1）则回退到 mockState()，界面代码不感知差异。
//   GET  /api/state  → 完整状态快照
//   POST /api/cmd    → 命令，返回 {ok, error?, rev}
//   GET  /api/saves  → 14 个存档槽
//   GET  /api/events → SSE，仅推送 rev
import type {
  BoxItem, Command, DecideStyle, InspectTarget, ProposalPreview, RedeployAsset, SaveSlot, SlipTargetKind, SpeechTone, SpyOp, State,
} from './types';
import { mockScene, mockState } from './mock';
import {
  SLOTS, reduceMock, saveMockSlot, loadMockSlot, deleteMockSlot, renameMockSlot, listMockSlots, mockProposalPreview,
} from './mockReducer';
import { normalizeV4State } from './util/v2';

const params = new URLSearchParams(location.search);
/** ?mock=1 强制 mock（不请求后端） */
export const FORCE_MOCK = params.get('mock') === '1';
/** ?scene=1 启动时直接打开 mock 场景（仅 mock 模式有效） */
export const FORCE_SCENE = params.get('scene') === '1';

export type Mode = 'live' | 'mock';

export interface CmdResult {
  ok: boolean;
  error?: string;
  rev: number;
  /** mock 模式直接带回新状态；live 模式需要重新拉取 */
  state?: State;
}

export { SLOTS };
export type { SaveSlot };

let mode: Mode = 'mock';
let mock: State | null = null;
let lastRev = -1;

export function getMode(): Mode {
  return mode;
}

function clone<T>(v: T): T {
  return JSON.parse(JSON.stringify(v)) as T;
}

async function request(url: string, init?: RequestInit, timeoutMs = 1500): Promise<Response> {
  const ctl = new AbortController();
  const timer = setTimeout(() => ctl.abort(), timeoutMs);
  try {
    return await fetch(url, { ...init, signal: ctl.signal, headers: { Accept: 'application/json', ...(init?.headers ?? {}) } });
  } finally {
    clearTimeout(timer);
  }
}

async function fetchState(): Promise<State> {
  const res = await request('/api/state', undefined, 1500);
  if (!res.ok) throw new Error(`HTTP ${res.status}`);
  const s = (await res.json()) as State;
  if (!s || typeof s !== 'object' || !s.time || !s.headline) throw new Error('状态快照不完整');
  // 旧后端没有 V4 字段：在这里一次性补齐，界面层永远拿得到完整快照
  return normalizeV4State(s);
}

/** 启动：探测后端 → 成功则 live，失败则 mock。 */
export async function boot(): Promise<{ state: State; mode: Mode }> {
  if (!FORCE_MOCK) {
    try {
      const s = await fetchState();
      mode = 'live';
      lastRev = s.rev;
      return { state: s, mode };
    } catch (err) {
      console.info('[api] 后端未就绪，回退到 mock：', err instanceof Error ? err.message : err);
    }
  }
  mode = 'mock';
  mock = mockState();
  if (FORCE_SCENE) {
    const sc = mockScene();
    mock.scene = sc;
    const b = mock.box.find((x) => x.scene === sc.id);
    if (b) b.read = true;
  }
  return { state: clone(mock), mode };
}

/** 重新拉取状态（live）。mock 下返回当前 mock 状态。 */
export async function refresh(): Promise<State | null> {
  if (mode === 'mock') return mock ? clone(mock) : null;
  try {
    const s = await fetchState();
    lastRev = s.rev;
    return s;
  } catch (err) {
    console.warn('[api] 拉取状态失败：', err);
    return null;
  }
}

/** 发送命令。 */
export async function send(cmd: Command): Promise<CmdResult> {
  if (mode === 'mock') {
    if (!mock) return { ok: false, error: 'mock 未初始化', rev: 0 };
    const r = reduceMock(mock, cmd);
    return { ...r, state: clone(mock) };
  }
  try {
    const res = await request('/api/cmd', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(cmd),
    }, 4000);
    const body = (await res.json()) as { ok?: boolean; error?: string; rev?: number };
    const out: CmdResult = { ok: body.ok !== false && res.ok, error: body.error, rev: body.rev ?? lastRev };
    if (out.ok) {
      const s = await refresh();
      if (s) out.state = s;
    }
    return out;
  } catch (err) {
    return { ok: false, error: err instanceof Error ? err.message : '网络错误', rev: lastRev };
  }
}

/**
 * 红盒子「拆阅」：契约 2.1 —— 必须发 open_box（不能只发 mark_read）。
 * 后端负责：挂有场景就扣小时并打开场景；没有场景就标记已读。小时不足时返回 error。
 */
export async function openBoxItem(item: BoxItem | string): Promise<CmdResult> {
  const id = typeof item === 'string' ? item : item.id;
  return send({ cmd: 'open_box', box: id });
}

/**
 * 红盒子批红（V4 契约 1.1）：贴「本日办结」红签时同时发 action_slip:true 与 style:'push'，
 * 新旧后端都认；「交阁员办」这个自相矛盾的外壳已经彻底废除。
 */
export async function decideBox(box: string, option: string, actionSlip = false): Promise<CmdResult> {
  const style: DecideStyle = actionSlip ? 'push' : 'normal';
  return send({ cmd: 'decide_box', box, option, action_slip: actionSlip, style });
}

/** 给产线 / 科研 / 提案 / 情报贴一张「本日办结」红签（契约 1.1）。 */
export async function useActionSlip(targetKind: SlipTargetKind, targetId: string): Promise<CmdResult> {
  return send({ cmd: 'use_action_slip', target_kind: targetKind, target_id: targetId });
}

/** 战略预备队跨战区调防（契约 1.3）。 */
export async function redeploy(asset: RedeployAsset, fromTheater: string, toTheater: string, amount: number): Promise<CmdResult> {
  return send({ cmd: 'redeploy', asset, from_theater: fromTheater, to_theater: toTheater, amount });
}

/** 内阁私下政治交易（契约 1.4）。 */
export async function cabinetDeal(person: string, promise: string): Promise<CmdResult> {
  return send({ cmd: 'cabinet_deal', person, promise });
}

/** 发动一项丘吉尔奇谋（契约 1.5）。 */
export async function launchGambit(id: string): Promise<CmdResult> {
  return send({ cmd: 'launch_gambit', id });
}

/** 首相亲决：战时演说（冷却 7 天）。 */
export async function pmSpeech(tone: SpeechTone): Promise<CmdResult> {
  return send({ cmd: 'pm_speech', tone });
}

/** 首相亲决：突击视察（冷却 5 天）。 */
export async function pmInspect(target: InspectTarget): Promise<CmdResult> {
  return send({ cmd: 'pm_inspect', target });
}

/** XX 双面间谍欺骗行动（冷却 6 天）。 */
export async function spyOp(op: SpyOp): Promise<CmdResult> {
  return send({ cmd: 'spy_op', op });
}

/** 提案评估（契约 2.2）：推动力 / 阻力 / 资本 / 落地天数。live 走 /api/cmd，mock 本地算。 */
export async function proposalPreview(kind: string, payload: string): Promise<{ ok: boolean; preview?: ProposalPreview; error?: string }> {
  if (mode === 'mock') {
    if (!mock) return { ok: false, error: 'mock 未初始化' };
    const pv = mockProposalPreview(mock, kind, payload);
    return pv ? { ok: true, preview: pv } : { ok: false, error: '这个方案现在评估不了' };
  }
  try {
    const res = await request('/api/cmd', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ cmd: 'proposal_preview', kind, payload }),
    }, 4000);
    const j = (await res.json()) as ProposalPreview & { ok?: boolean; error?: string };
    if (!res.ok || j.ok === false) return { ok: false, error: j.error ?? `HTTP ${res.status}` };
    return { ok: true, preview: j };
  } catch (err) {
    return { ok: false, error: err instanceof Error ? err.message : '网络错误' };
  }
}

export interface SaveOpts { label?: string; note?: string; room?: string }

/** 存档。mock：localStorage；live：save 命令。 */
export async function save(slot: string, opts: SaveOpts = {}): Promise<CmdResult> {
  if (mode === 'mock' && mock) {
    saveMockSlot(slot, mock, opts.label, opts.note, opts.room);
    mock.rev += 1;
    return { ok: true, rev: mock.rev, state: clone(mock) };
  }
  return send({ cmd: 'save', slot, label: opts.label, note: opts.note, room: opts.room });
}

/** 读档。mock：localStorage；live：load 命令。 */
export async function load(slot: string): Promise<CmdResult> {
  if (mode === 'mock' && mock) {
    const s = loadMockSlot(slot);
    if (!s) return { ok: false, error: '该存档位是空的', rev: mock.rev };
    // 存档里的 rev 是旧的：直接 +1 会让 rev 倒退，store.setState 会把这帧当"乱序到达的旧状态"丢掉，
    // 界面就卡在读档前不动了。rev 必须单调递增。
    const next = Math.max(mock.rev, s.rev ?? 0) + 1;
    mock = s;
    mock.rev = next;
    return { ok: true, rev: mock.rev, state: clone(mock) };
  }
  return send({ cmd: 'load', slot });
}

/** 删除存档（契约 2.5）。 */
export async function deleteSave(slot: string): Promise<CmdResult> {
  if (mode === 'mock' && mock) {
    deleteMockSlot(slot);
    mock.rev += 1;
    return { ok: true, rev: mock.rev, state: clone(mock) };
  }
  return send({ cmd: 'delete_save', slot });
}

/** 重命名 / 改备注（契约 2.5）。 */
export async function renameSave(slot: string, label?: string, note?: string): Promise<CmdResult> {
  if (mode === 'mock' && mock) {
    renameMockSlot(slot, label, note);
    mock.rev += 1;
    return { ok: true, rev: mock.rev, state: clone(mock) };
  }
  return send({ cmd: 'rename_save', slot, label, note });
}

/** 全部 14 个槽位：后端没给到的槽补成空槽，界面永远画满网格。 */
export async function listSlots(): Promise<SaveSlot[]> {
  if (mode === 'mock') return listMockSlots();
  try {
    const res = await fetch('/api/saves', { headers: { Accept: 'application/json' } });
    if (res.ok) {
      const raw = (await res.json()) as SaveSlot[];
      if (Array.isArray(raw)) {
        const bySlot = new Map(raw.map((s) => [String(s.slot), s]));
        return SLOTS.map((slot) => {
          const hit = bySlot.get(slot);
          return hit ? { ...hit, slot, empty: !!hit.empty } : { slot, empty: true };
        });
      }
    }
  } catch {
    /* 忽略：返回空列表 */
  }
  return SLOTS.map((slot) => ({ slot, empty: true }));
}

/** SSE：后端 rev 变化时回调（仅 live）。 */
export function subscribeRev(onRev: (rev: number) => void): () => void {
  if (mode !== 'live') return () => {};
  let es: EventSource | null = null;
  try {
    es = new EventSource('/api/events');
    es.addEventListener('rev', (ev) => {
      const rev = Number((ev as MessageEvent).data);
      if (Number.isFinite(rev) && rev !== lastRev) {
        lastRev = rev;
        onRev(rev);
      }
    });
  } catch (err) {
    console.warn('[api] SSE 订阅失败：', err);
  }
  return () => es?.close();
}
