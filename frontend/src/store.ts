// 可观察状态仓库：游戏状态（后端快照）+ 界面状态（房间、选中文件、toast）。
// 视图层只做两件事：订阅 store、在数据变化时重绘自己。不引入任何框架。
import type { BoxItem, Command, DirectiveStep, State } from './types';
import * as api from './api';
import { append, type Child } from './dom';
import { lensOf } from './util/format';
import { audio } from './audio/engine';
import { battleOf, bulletinNeedsAttention } from './util/v2';

export type RoomId = 'map' | 'focus' | 'cabinet' | 'study' | 'chartwell' | 'diary';

export interface RoomDef {
  id: RoomId;
  zh: string;
  en: string;
  icon: string;
}

export const ROOMS: RoomDef[] = [
  { id: 'map', zh: '地图室', en: 'MAP ROOM', icon: 'map' },
  { id: 'focus', zh: '国策', en: 'WAR PRIORITIES', icon: 'decision' },
  { id: 'cabinet', zh: '内阁', en: 'CABINET', icon: 'cabinet' },
  { id: 'study', zh: '书房', en: 'STUDY', icon: 'study' },
  { id: 'chartwell', zh: '查特韦尔', en: 'CHARTWELL', icon: 'chartwell' },
  { id: 'diary', zh: '日记', en: 'DIARY', icon: 'diary' },
];

export interface Toast {
  id: number;
  text: string;
  kind: 'info' | 'error';
}

export interface UI {
  room: RoomId;
  mode: api.Mode;
  booted: boolean;
  error: string | null;
  toasts: Toast[];
  selectedBox: string | null;
  /** 红盒子是否展开（默认收起；有待决件时由 AgendaBar / RedBox 打开）。 */
  redboxOpen: boolean;
  /** 地图室当前打开的抽屉面板。 */
  mapTab: string | null;
  /** 标题画面是否显示。 */
  title: boolean;
  /** 这一局是否已经动过（新游戏要不要确认）。 */
  dirty: boolean;
  /** 「白厅每日战报与今日要务」弹窗是否打开。 */
  bulletinOpen: boolean;
  /** 弹窗打开时先滚到哪个板块。 */
  bulletinFocus: 'report' | 'directive';
  /** 今天早上有重大失守 / 高伤亡：顶栏与待办上的红点。 */
  bulletinAlert: boolean;
  /** 要地图飞过去定位的区域 id（战报 / 要务一键定位）。 */
  mapFocusRegion: string | null;
  /** 定位请求的序号：同一个区域连续点两次也要重新飞一次。 */
  mapFocusSeq: number;
  /** 要弹出「战地指挥卡」的战场 id（地图标徽点击 / 战报「直达战场」）。 */
  battleFocusId: string | null;
  /** 战地指挥卡的请求序号：同一个战场连点两次也要重新弹一次。 */
  battleFocusSeq: number;
}

export type Listener = () => void;

/** 视图组件的统一形状。 */
export interface Component {
  el: HTMLElement;
  update(): void;
}

const NORENDER = typeof location !== 'undefined' && new URLSearchParams(location.search).has('norender');

/** 地图室底部抽屉的 6 个高内聚标签（契约 24 §2.1）。 */
export const MAP_TABS = ['战局与调防', '军工与科研', '海空生命线', '情报与暗战', '外交与同盟', '首相亲决'] as const;
export type MapTab = (typeof MAP_TABS)[number];

/** 旧标签名 / 后端 tab_hint → 6 个新标签：点击危机或生死簿绝不落空。 */
export const TAB_ALIASES: Record<string, MapTab> = {
  theater: '战局与调防', 战区: '战局与调防', 战区训令: '战局与调防', 战局: '战局与调防', 战局与调防: '战局与调防',
  deployment: '战局与调防', redeploy: '战局与调防', 调防: '战局与调防', 预备队: '战局与调防',
  production: '军工与科研', 生产: '军工与科研', research: '军工与科研', 科研: '军工与科研', 军工: '军工与科研', 军工与科研: '军工与科研',
  naval: '海空生命线', sea_air: '海空生命线', 海空: '海空生命线', 海空生命线: '海空生命线',
  intel: '情报与暗战', 情报: '情报与暗战', 情报与暗战: '情报与暗战',
  diplomacy: '外交与同盟', 外交: '外交与同盟', 外交与同盟: '外交与同盟',
  desk: '首相亲决', pm: '首相亲决', 亲决: '首相亲决', 首相亲决: '首相亲决',
  campaign: '首相亲决', 竞选: '首相亲决',
};

/** 把任意 tab 名归一到 6 个新标签；认不出来返回 null。 */
export function normalizeMapTab(raw: string | null | undefined): MapTab | null {
  if (!raw) return null;
  const key = raw.trim();
  if (!key) return null;
  return TAB_ALIASES[key] ?? (MAP_TABS.includes(key as MapTab) ? (key as MapTab) : null);
}

export class Store {
  state: State | null = null;
  ui: UI = {
    room: 'map',
    mode: 'mock',
    booted: false,
    error: null,
    toasts: [],
    selectedBox: null,
    redboxOpen: false,
    mapTab: null,   // 默认收起：地图占满房间；议程条上的"战区训令"或左侧标签点开抽屉
    title: true,
    dirty: false,
    bulletinOpen: false,
    bulletinFocus: 'report',
    bulletinAlert: false,
    mapFocusRegion: null,
    mapFocusSeq: 0,
    battleFocusId: null,
    battleFocusSeq: 0,
  };

  private listeners = new Set<Listener>();
  private shownToasts = new Set<string>();
  /** 已经弹到过的最高通知序号（新开一局时后端序号从 1 重新起算，这里要跟着归零）。 */
  private toastHigh = 0;
  private toastSeq = 0;
  private toastQueue: Toast[] = [];
  private lastAdvanceAt = 0;
  private lastAutoDate = '';
  private clockTimer: number | null = null;
  private unsubRev: (() => void) | null = null;
  /** 已经看过红点的那一天战报。 */
  private bulletinSeenDate = '';

  subscribe(fn: Listener): () => void {
    this.listeners.add(fn);
    return () => this.listeners.delete(fn);
  }

  private pending = false;
  private scheduled = false;

  /**
   * 广播：默认合并到当前宏任务末尾（微任务）再统一重绘。
   * 一条命令回来往往连着 setState → pushToast → setUI 三四次 emit，同步广播就是三四轮
   * 全组件重绘（顶栏 / 地图 / 红盒子 / 待办 ……），其中大半是"数据变了但看得见的东西没变"。
   * 微任务仍然赶在浏览器绘制之前，语义上与同步广播等价，只是把同一批里的重复轮次合成一轮。
   */
  emit(): void {
    this.syncBoxOpen();
    // ?norender：自动化排查用——只收状态不重绘（定位"渲染进程被撑爆"到底是不是重绘造成的）
    if (NORENDER) return;
    this.pending = true;
    if (this.scheduled) return;
    this.scheduled = true;
    queueMicrotask(() => {
      this.scheduled = false;
      let guard = 0;
      // 监听器里再 emit（抽屉与红盒子互相收放）时补跑一轮；最多 8 轮，防止互相触发死循环
      while (this.pending && guard++ < 8) {
        this.pending = false;
        for (const fn of [...this.listeners]) fn();
      }
      this.pending = false;
    });
  }

  // ---- 状态写入 ----
  setState(s: State): void {
    // 乱序到达的旧状态直接丢掉：命令响应与 SSE 刷新会赛跑，不能让旧的一帧盖掉新的一帧
    if (this.state && s.rev < this.state.rev) return;
    // 红盒子新件 → 电报哔声
    if (this.state) {
      const before = new Set(this.state.box.map((b) => b.id));
      if (s.box.some((b) => !before.has(b.id))) audio.telegram();
    }
    this.state = s;
    audio.sync(s, this.ui.room, this.ui.title);
    // 新的一天第一份战报：有重大失守 / 高伤亡就给红点（只看一次，看过就不再弹）
    const bDate = s.bulletin?.date ?? '';
    if (bDate && bDate !== this.bulletinSeenDate) {
      this.bulletinSeenDate = bDate;
      this.ui.bulletinAlert = bulletinNeedsAttention(s);
    }
    // 自动存档：每天第一次、没有场景打开时写一次（标题画面的"继续"读它）
    if (!s.scene && s.time.date !== this.lastAutoDate) {
      this.lastAutoDate = s.time.date;
      if (this.ui.booted) void this.save('auto', {}, true);
    }
    // 后端 toasts 队列：每条只展示一次。
    // 后端给每条通知一个唯一序号（toast_first + i，序号只增不减），前端记下已弹到的最高序号；
    // 旧的后端 / mock 没有序号，就退回"日期 + 文字"去重。
    const toastList = s.toasts ?? [];
    if (typeof s.toast_first === 'number') {
      for (let i = 0; i < toastList.length; i++) {
        const id = s.toast_first + i;
        if (id <= this.toastHigh) continue;
        this.toastHigh = id;
        this.pushToast(toastList[i], 'info');
      }
    } else {
      for (const text of toastList) {
        const key = `${s.time.date}|${text}`;
        if (this.shownToasts.has(key)) continue;
        this.shownToasts.add(key);
        this.pushToast(text, 'info');
      }
      // 一局两千天，这个集合不能无限长：超过上限就整体清空（重复弹一次旧通知的代价远小于内存慢慢涨）
      if (this.shownToasts.size > 400) this.shownToasts.clear();
    }
    if (this.ui.selectedBox && !s.box.some((b) => b.id === this.ui.selectedBox)) {
      this.ui.selectedBox = null;
    }
    // 场景开着时桌面不显示通知：正在显示的收回队列，演完回到房间再放出来
    if (s.scene) {
      if (this.ui.toasts.length) {
        this.toastQueue.unshift(...this.ui.toasts);
        this.ui.toasts = [];
        if (this.toastQueue.length > 6) this.toastQueue.length = 6;
      }
    } else if (!this.ui.toasts.length && this.toastQueue.length) {
      this.showToast(this.toastQueue.shift()!);
    }
    this.applyLens();
    this.emit();
  }

  /**
   * 这一局是不是还没动过：前端没下过推进类命令，服务端的阶段计数也还是 0。
   * （只靠前端 dirty 不够：刷新页面 / 读档之后 dirty 是 false，可服务端那一局早就走了很远，
   *   这时点"新游戏"必须真的重开，而不是直接进到旧局里。）
   */
  get fresh(): boolean {
    return !this.ui.dirty && (this.state?.time?.tick ?? 0) === 0;
  }

  /**
   * 红盒子开合同步到 <html data-box-open>：地图室顶部危机条据此决定要不要折成两行
   * （契约 24 B7）。只在值真的变了时才写 DOM——挂在 <html> 上的属性每次写都会让整份样式重算。
   */
  private boxOpenSig = '';
  private syncBoxOpen(): void {
    if (typeof document === 'undefined') return;
    const open = this.ui.redboxOpen ? 'true' : 'false';
    if (open === this.boxOpenSig) return;
    this.boxOpenSig = open;
    document.documentElement.dataset.boxOpen = open;
  }

  /** 跳到某个房间；可同时打开红盒子或地图抽屉。 */
  go(room: RoomId, patch: Partial<UI> = {}): void {
    this.setUI({ room, ...patch });
  }

  /** 打开「白厅每日战报与今日要务」弹窗；看过就摘掉红点。 */
  openBulletin(focus: 'report' | 'directive' = 'report'): void {
    this.ui.bulletinOpen = true;
    this.ui.bulletinFocus = focus;
    this.ui.bulletinAlert = false;
    this.emit();
  }

  closeBulletin(): void {
    if (!this.ui.bulletinOpen) return;
    this.ui.bulletinOpen = false;
    this.emit();
  }

  /** 战报 / 要务一键定位：回地图室，让地图飞到那个区域并高亮；tab 打开指定抽屉。 */
  focusRegion(regionId: string, tab: string | null = null): void {
    if (!regionId) return;
    this.ui.mapFocusRegion = regionId;
    this.ui.mapFocusSeq += 1;
    this.ui.bulletinOpen = false;
    this.ui.battleFocusId = null;
    this.ui.room = 'map';
    this.ui.mapTab = normalizeMapTab(tab);
    if (this.state) audio.sync(this.state, this.ui.room, this.ui.title);
    this.emit();
  }

  /** 打开「战地指挥卡」：地图飞到战场所在区域，同时弹出可一键干预的指挥卡。 */
  openBattle(battleId: string): void {
    if (!battleId) return;
    const b = battleOf(this.state, battleId);
    this.ui.battleFocusId = battleId;
    this.ui.battleFocusSeq += 1;
    this.ui.bulletinOpen = false;
    this.ui.room = 'map';
    this.ui.mapTab = null;
    if (b) {
      this.ui.mapFocusRegion = b.region_id;
      this.ui.mapFocusSeq += 1;
    }
    if (this.state) audio.sync(this.state, this.ui.room, this.ui.title);
    this.emit();
  }

  closeBattle(): void {
    if (!this.ui.battleFocusId) return;
    this.ui.battleFocusId = null;
    this.emit();
  }

  /** 首要生死簿的一步直达：跳房间 / 开抽屉 / 打开红盒子 / 地图定位。 */
  runDirectiveStep(step: DirectiveStep): void {
    const rooms: RoomId[] = ['map', 'focus', 'cabinet', 'study', 'chartwell', 'diary'];
    const room = (rooms.includes(step.room as RoomId) ? step.room : 'map') as RoomId;
    const patch: Partial<UI> = { bulletinOpen: false, room };
    if (room === 'map') {
      if (step.tab === 'redbox') {
        patch.redboxOpen = true;
        patch.mapTab = null;
      } else {
        // 后端给的 tab 名要对得上地图室的 6 个抽屉：认不出来的别名退回「战局与调防」
        patch.mapTab = normalizeMapTab(step.tab) ?? '战局与调防';
      }
    }
    if (step.box_id) {
      patch.selectedBox = step.box_id;
      patch.redboxOpen = true;
    }
    if (step.region_id) {
      this.ui.mapFocusRegion = step.region_id;
      this.ui.mapFocusSeq += 1;
      patch.mapTab = null;
    }
    this.setUI(patch);
  }

  setUI(patch: Partial<UI>): void {
    Object.assign(this.ui, patch);
    if ((patch.room || patch.title !== undefined) && this.state) audio.sync(this.state, this.ui.room, this.ui.title);
    this.emit();
  }

  pushToast(text: string, kind: Toast['kind'] = 'info'): void {
    const t = { id: ++this.toastSeq, text, kind };
    if (this.ui.toasts.length || this.state?.scene) {   // 一次只显示一条；场景开着时先排队
      this.toastQueue.push(t);
      if (this.toastQueue.length > 6) this.toastQueue.shift();
      return;
    }
    this.showToast(t);
  }

  private showToast(t: Toast): void {
    this.ui.toasts = [t];
    this.emit();
    window.setTimeout(() => this.dismissToast(t.id), t.kind === 'error' ? 6500 : 4200);
  }

  dismissToast(id: number): void {
    const next = this.ui.toasts.filter((t) => t.id !== id);
    if (next.length === this.ui.toasts.length) return;
    this.ui.toasts = next;
    const q = this.state?.scene ? undefined : this.toastQueue.shift();   // 场景开着时继续排队
    if (q) this.showToast(q);
    else this.emit();
  }

  /** 情绪透镜与动效偏好写到根元素，CSS 变量统一驱动。 */
  private lensSig = '';
  private applyLens(): void {
    if (NORENDER) return;
    const s = this.state;
    const mood = s ? lensOf(s.mind.episode) : 'euthymia';
    const prologue = isPrologue(s) ? 'true' : 'false';
    const reduce = s?.game.reduce_motion || window.matchMedia?.('(prefers-reduced-motion: reduce)').matches;
    const motion = reduce ? 'reduced' : 'full';
    // 只在值真的变了才写 DOM：这三个属性挂在 <html> 上，每次写都会让整份样式失效重算。
    // 快进时每秒几十次状态更新，无条件写会把 GPU 进程撑到崩溃。
    // 日内四时段：驱动 shell.css 的环境光影（晨 / 昼 / 暮 / 夜）
    const phase = s ? s.time.phase : 'morning';
    const sig = `${mood}|${prologue}|${motion}|${phase}`;
    if (sig === this.lensSig) return;
    this.lensSig = sig;
    const root = document.documentElement;
    root.dataset.mood = mood;
    root.dataset.prologue = prologue;
    root.dataset.motion = motion;
    root.dataset.phase = phase;
  }

  // ---- 启动 ----
  async boot(): Promise<void> {
    try {
      const { state, mode } = await api.boot();
      this.ui.mode = mode;
      // 页面刚打开时后端还留着上一局最后几条通知：那些已经弹过了，不重放。
      if (typeof state.toast_first === 'number' && state.toasts?.length) {
        this.toastHigh = state.toast_first + state.toasts.length - 1;
      }
      this.setState(state);
      this.unsubRev = api.subscribeRev(() => void this.onRemoteRev());
    } catch (err) {
      this.ui.error = err instanceof Error ? err.message : String(err);
      this.emit();
      return;
    }
    this.lastAdvanceAt = performance.now();
    this.clockTimer = window.setInterval(() => void this.clock(), 250);
    this.ui.booted = true;
    this.emit();
  }

  private refreshing = false;
  private refreshAgain = false;
  private async onRemoteRev(): Promise<void> {
    // 合并刷新：后端连推多次 rev 时，最多一次在飞 + 一次待办，不让几十个 /api/state 和重绘堆起来
    if (this.refreshing) { this.refreshAgain = true; return; }
    this.refreshing = true;
    try {
      do {
        this.refreshAgain = false;
        const s = await api.refresh();
        if (s) this.setState(s);
      } while (this.refreshAgain);
    } finally {
      this.refreshing = false;
    }
  }

  /** 自动推进：mock 模式下由前端计时（6s / 3s / 1.5s）；live 模式由后端负责。 */
  private async clock(): Promise<void> {
    const s = this.state;
    if (!s || this.ui.mode !== 'mock' || s.time.paused || s.scene) return;
    const interval = 6000 / Math.max(1, Math.min(3, s.time.speed));
    if (performance.now() - this.lastAdvanceAt < interval) return;
    this.lastAdvanceAt = performance.now();
    await this.send({ cmd: 'advance' });
  }

  // ---- 命令 ----
  /** 最近一次失败的命令原话：界面上的行内错误用它，别自己编原因。 */
  lastError: string | null = null;

  async send(cmd: Command): Promise<boolean> {
    const r = await api.send(cmd);
    if (r.state) this.setState(r.state);
    this.lastError = r.ok ? null : (r.error ?? '命令没有成功');
    if (!r.ok && r.error) this.pushToast(r.error, 'error');
    if (cmd.cmd === 'advance' || cmd.cmd === 'resume' || cmd.cmd === 'speed') this.lastAdvanceAt = performance.now();
    if (r.ok && (cmd.cmd === 'advance' || cmd.cmd === 'choose' || cmd.cmd === 'next')) this.ui.dirty = true;
    if (r.ok && cmd.cmd === 'restart') { this.ui.dirty = false; this.toastHigh = 0; }
    return r.ok;
  }

  /**
   * 红盒子「拆阅」：选中 + 发 open_box（契约 2.1）。
   * 挂有场景则由后端打开场景；小时不足时返回 false 并弹错误 toast。
   */
  async openBox(item: BoxItem, opts: { open?: boolean } = {}): Promise<boolean> {
    this.ui.selectedBox = item.id;
    const shouldOpen = opts.open !== false;
    if (!shouldOpen) {
      this.emit();
      return true;
    }
    if (!item.read || item.scene) {
      const r = await api.openBoxItem(item);
      if (r.state) this.setState(r.state);
      if (!r.ok) {
        this.lastError = r.error ?? '拆阅没有成功';
        if (r.error) this.pushToast(r.error, 'error');
        this.emit();
        return false;
      }
      this.lastError = null;
      return true;
    }
    this.emit();
    return true;
  }

  /** 存档：可带自定义标题 / 备注 / 所在房间。 */
  async save(slot: string, opts: api.SaveOpts = {}, quiet = false): Promise<boolean> {
    const r = await api.save(slot, { room: this.ui.room, ...opts });
    if (r.state) this.setState(r.state);
    const name = slot === 'auto' ? '自动存档' : slot === 'quick' ? '快速存档' : `存档位 ${slot}`;
    // 自动存档每天一次：不弹通知（弹了就是每天一条刷屏），失败才说一声
    if (!quiet || !r.ok) this.pushToast(r.ok ? `已存入${name}${opts.label ? `：${opts.label}` : ''}` : r.error ?? '存档失败', r.ok ? 'info' : 'error');
    return r.ok;
  }

  async load(slot: string): Promise<boolean> {
    const r = await api.load(slot);
    if (r.state) this.setState(r.state);
    const name = slot === 'auto' ? '自动存档' : slot === 'quick' ? '快速存档' : `存档位 ${slot}`;
    this.pushToast(r.ok ? `已读取${name}` : r.error ?? '读档失败', r.ok ? 'info' : 'error');
    return r.ok;
  }

  /** 删除存档（契约 2.5）。 */
  async deleteSave(slot: string): Promise<boolean> {
    const r = await api.deleteSave(slot);
    if (r.state) this.setState(r.state);
    this.pushToast(r.ok ? `已删除存档位 ${slot}` : r.error ?? '删除失败', r.ok ? 'info' : 'error');
    return r.ok;
  }

  /** 重命名 / 改备注（契约 2.5）。 */
  async renameSave(slot: string, label?: string, note?: string): Promise<boolean> {
    const r = await api.renameSave(slot, label, note);
    if (r.state) this.setState(r.state);
    this.pushToast(r.ok ? '存档信息已更新' : r.error ?? '改名失败', r.ok ? 'info' : 'error');
    return r.ok;
  }

  /** 查特韦尔：与家人 / 人物线互动（契约 2.4）。 */
  async personAction(person: string, action: string): Promise<boolean> {
    const r = await api.send({ cmd: 'person_action', person, action });
    if (r.state) this.setState(r.state);
    if (!r.ok && r.error) this.pushToast(r.error, 'error');
    return r.ok;
  }

  /** 宠物互动（契约 2.4）：不耗小时，每天一次。 */
  async petInteract(pet: string): Promise<boolean> {
    const r = await api.send({ cmd: 'pet_interact', pet });
    if (r.state) this.setState(r.state);
    if (!r.ok && r.error) this.pushToast(r.error, 'error');
    return r.ok;
  }

  dispose(): void {
    if (this.clockTimer !== null) window.clearInterval(this.clockTimer);
    this.unsubRev?.();
  }
}

export const store = new Store();

/** 是否序章（荒野岁月）。以日期为准：后端标记可能因调试跳转或旧存档而与日期矛盾，
 *  两者不一致时信日期——否则序章模式会把房间、待办、红盒子全藏掉，只剩一条顶栏。 */
export function isPrologue(s: State | null): boolean {
  return !!s && !!s.game.prologue && s.time.date < '1940-01-01';
}

/** 小工具：仅在签名变化时重建子树，避免每帧重排。 */
export function memo(el: HTMLElement, sig: string, build: () => Child): void {
  if (el.dataset.sig === sig) return;
  el.dataset.sig = sig;
  el.textContent = '';
  const frag = document.createDocumentFragment();
  append(frag, build());
  el.appendChild(frag);
}
