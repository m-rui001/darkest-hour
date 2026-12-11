// V2 核心玩法的共享派生量：危机条 / 首相桌面 / 双相玩法效应。
// 规则：后端给了就用后端的；后端字段还没回来（旧版本、读旧档）就按契约里的默认值安全兜底，
//       界面永远画得出来，绝不因为缺字段而崩或空白。
import type {
  ActiveBattle, AllowedPosture, Assessment, Band, BattleIntervention, BattleKind, BoxImpact, BoxItem, BoxOption, Bulletin,
  CabinetDeal, CabinetState, Campaign, CampaignKind, ChurchillFeel, Crisis, CrisisUrgency, DealOption, Deployment,
  DeploymentTheater, Desk, DeskAction, Directive, DirectiveStep, DirectiveUrgency, Episode, Gambit, ImpactDir, InspectTarget,
  Intel, IntelActionKey, IntelMark, IntelOp, IntelSource, InviteOdds, LeakBand, Mind, MoodFit, OptionTone, Person, Phase,
  PlayEffect, PostureId, RedeployAsset, Research, ResearchActive, ResearchAvail, ResearchBand, ResearchFailed, SpeechTone, SpyOp,
  State, TerritoryChange, Theater, ThreatLevel, TransitItem,
} from '../types';
import { h } from '../dom';
import { PHASE_SHORT } from './format';

/** 紧急度排序：危急 > 紧迫 > 警戒 */
export const URGENCY_RANK: Record<CrisisUrgency, number> = { critical: 0, high: 1, watch: 2 };
export const URGENCY_ZH: Record<CrisisUrgency, string> = { critical: '危急', high: '紧迫', watch: '警戒' };

/** 契约 2.2 的四张演说卡（后端没给 desk 时的兜底；hint 一律丘吉尔第一人称） */
const SPEECH_CARDS: DeskAction[] = [
  {
    id: 'defiant', label: '铁血死战演说', hours: 2, cost_cap: 2, available: true,
    hint: '告诉下院和希特勒，哪怕退到海滩我们也不谈和。',
    effect: '国家意志与战争支持明显上扬，压住内阁里的主和暗流',
    energy_cost: 6,
  },
  {
    id: 'warmth', label: '炉边慰民广播', hours: 1, cost_cap: 1, available: true,
    hint: '防空洞里的伦敦人熬了一夜，我该亲自对着麦克风说几句实在话。',
    effect: '公众信任与国家意志回升，伦敦人的心会稳一些',
    energy_cost: 4,
  },
  {
    id: 'america', label: '隔海致辞华盛顿', hours: 2, cost_cap: 2, available: true,
    hint: '让罗斯福和美国国会明白，我们不是在替自己一个人挨炸。',
    effect: '美国态度与战争支持上升，为后续援助铺路',
    energy_cost: 6,
  },
  {
    id: 'mockery', label: '痛斥轴心国', hours: 1, cost_cap: 1, available: true,
    hint: '用几句狠辣的笑话戳破那家伙的气焰，顺便给陆军提提神。',
    effect: '军队士气与报界支持上升，前线更容易听进硬话',
    energy_cost: 4,
  },
];

/** 契约 2.2 的四张视察卡 */
const INSPECT_CARDS: DeskAction[] = [
  {
    id: 'east_end', label: '视察伦敦东区', hours: 2, cost_cap: 0, available: true,
    hint: '穿上大衣钻进瓦砾堆里转一圈，比发十份公报管用。',
    effect: '公众信任与国家意志提振，伦敦东区士气回升',
    energy_cost: 12,
  },
  {
    id: 'fighter_cmd', label: '赴战斗机司令部', hours: 2, cost_cap: 0, available: true,
    hint: '去宾利修道院盯着标图桌，让道丁和飞行员知道我在他们身后。',
    effect: '制空权与本土战区士气提振，撤退与防空窗口更稳',
    energy_cost: 10,
  },
  {
    id: 'shipyard', label: '督查克莱德船厂', hours: 2, cost_cap: 1, available: true,
    hint: '商船沉得太快了，得亲自去船坞把工人的火点起来。',
    effect: '商船与护航产线效率提振，大西洋生命线回血',
    energy_cost: 14,
  },
  {
    id: 'home_guard', label: '检阅本土防卫军', hours: 1, cost_cap: 0, available: true,
    hint: '虽说不少人手里还是猎枪，但他们得相信海岸线守得住。',
    effect: '本土战区士气与准备度提振，海岸防线更可信',
    energy_cost: 6,
  },
];

/** 契约 2.2 的四项谍战行动（risk = Ultra 泄露风险） */
const SPY_OP_CARDS: DeskAction[] = [
  {
    id: 'decoy_convoy', label: '佯动护航航线', hours: 1, cost_cap: 2, available: true,
    risk: '暴露风险：小幅上升',
    hint: '让双面特工往柏林递一份假船期，把狼群引到空海域去。',
    effect: '周沉没下降，大西洋生命线危机推进',
    energy_cost: 4,
  },
  {
    id: 'fake_landing', label: '散布虚假登陆情报', hours: 2, cost_cap: 3, available: true,
    risk: '暴露风险：明显上升',
    hint: '在无线电里造出一支假军团，逼德军把装甲师锁在别处。',
    effect: '敌方前线推进放缓，敦刻尔克窗口与战区危机推进',
    energy_cost: 7,
  },
  {
    id: 'double_cross', label: 'XX 委员会反间策反', hours: 1, cost_cap: 2, available: true,
    risk: '暴露风险：小幅上升',
    hint: '把抓住的德国间谍养起来喂假料，长远比直接绞死值钱。',
    effect: '双面间谍增加，后续欺骗行动更稳',
    energy_cost: 4,
  },
  {
    id: 'protect_ultra', label: '封锁密码线索', hours: 1, cost_cap: 0, available: true,
    risk: '暴露风险：明显下降（前线暂时承压）',
    hint: '忍痛压下一条太露骨的破译电报，保住布莱切利园的眼睛。',
    effect: 'Ultra 泄露大幅下降；短期前线推进会吃紧',
    energy_cost: 3,
  },
];

export const SPEECH_TONES: SpeechTone[] = ['defiant', 'warmth', 'america', 'mockery'];
export const INSPECT_TARGETS: InspectTarget[] = ['east_end', 'fighter_cmd', 'shipyard', 'home_guard'];
export const SPY_OPS: SpyOp[] = ['decoy_convoy', 'fake_landing', 'double_cross', 'protect_ultra'];

const DEFAULT_DESK: Desk = {
  speech_cd: 0, inspect_cd: 0, spy_cd: 0,
  speeches: SPEECH_CARDS, inspections: INSPECT_CARDS, spy_ops: SPY_OP_CARDS,
};

/** 契约 2.2 的默认桌面（mock 与后端缺字段时的共同兜底）：每次给一份新拷贝。 */
export function defaultDesk(enabled = true): Desk {
  const reason = enabled ? undefined : '当前战局尚未开放这项首相指令';
  const card = (a: DeskAction): DeskAction => ({ ...a, available: enabled, reason });
  return {
    speech_cd: DEFAULT_DESK.speech_cd,
    inspect_cd: DEFAULT_DESK.inspect_cd,
    spy_cd: DEFAULT_DESK.spy_cd,
    speeches: SPEECH_CARDS.map(card),
    inspections: INSPECT_CARDS.map(card),
    spy_ops: SPY_OP_CARDS.map(card),
  };
}

function num(v: unknown, dflt: number): number {
  return typeof v === 'number' && Number.isFinite(v) ? v : dflt;
}

function str(v: unknown, dflt: string): string {
  return typeof v === 'string' && v.trim() ? v : dflt;
}

/** 后端给的一组动作按 id 覆盖默认卡：保留默认的第一人称文案兜底，字段缺失也不会崩。 */
function mergeActions(fallback: DeskAction[], given: DeskAction[] | undefined): DeskAction[] {
  if (!Array.isArray(given) || !given.length) {
    return fallback.map((a) => ({ ...a, available: false, reason: '当前战局尚未提供这组首相指令' }));
  }
  const byId = new Map(given.filter((g) => g && typeof g.id === 'string').map((g) => [g.id, g]));
  const out: DeskAction[] = fallback.map((def) => {
    const g = byId.get(def.id);
    if (!g) return { ...def };
    return {
      ...def,
      label: str(g.label, def.label),
      hint: str(g.hint, def.hint),
      hours: num(g.hours, def.hours),
      cost_cap: num(g.cost_cap, def.cost_cap),
      available: g.available !== false,
      reason: typeof g.reason === 'string' && g.reason ? g.reason : undefined,
      risk: deskRiskOf(g) ?? def.risk,
      effect: typeof g.effect === 'string' && g.effect ? g.effect : def.effect,
      energy_cost: num(g.energy_cost, def.energy_cost ?? 0),
      window: typeof g.window === 'string' && g.window.trim() ? g.window : undefined,
    };
  });
  // 后端多给的卡（将来扩充）也照单全收
  for (const g of given) {
    if (!g || typeof g.id !== 'string' || out.some((o) => o.id === g.id)) continue;
    out.push({
      id: g.id,
      label: str(g.label, g.id),
      hint: str(g.hint, ''),
      hours: num(g.hours, 1),
      cost_cap: num(g.cost_cap, 0),
      available: g.available !== false,
      reason: typeof g.reason === 'string' && g.reason ? g.reason : undefined,
      risk: deskRiskOf(g),
      effect: typeof g.effect === 'string' && g.effect ? g.effect : undefined,
      energy_cost: num(g.energy_cost, 0),
      window: typeof g.window === 'string' && g.window.trim() ? g.window : undefined,
    });
  }
  return out;
}

/** 首相桌面：后端 desk 优先，逐字段兜底。 */
export function deskOf(s: State | null | undefined): Desk {
  const d = s?.desk;
  if (!d) return defaultDesk(false);
  return {
    speech_cd: Math.max(0, Math.round(num(d.speech_cd, 0))),
    inspect_cd: Math.max(0, Math.round(num(d.inspect_cd, 0))),
    spy_cd: Math.max(0, Math.round(num(d.spy_cd, 0))),
    speeches: mergeActions(SPEECH_CARDS, d.speeches),
    inspections: mergeActions(INSPECT_CARDS, d.inspections),
    spy_ops: mergeActions(SPY_OP_CARDS, d.spy_ops),
  };
}

/** 紧迫危机条：只留字段齐全的条目，最危急的排最前。 */
export function crisesOf(s: State | null | undefined): Crisis[] {
  const raw = s?.crises;
  if (!Array.isArray(raw)) return [];
  const out: Crisis[] = [];
  for (const c of raw) {
    if (!c || typeof c !== 'object' || typeof c.id !== 'string' || !c.id) continue;
    const urgency: CrisisUrgency = c.urgency === 'critical' || c.urgency === 'high' || c.urgency === 'watch' ? c.urgency : 'watch';
    out.push({
      id: c.id,
      title: str(c.title, '未命名的危机'),
      urgency,
      progress: num(c.progress, 0),
      target: Math.max(1, num(c.target, 100)),
      days_left: Math.max(0, Math.round(num(c.days_left, 0))),
      trend: num(c.trend, 0),
      summary: str(c.summary, ''),
      stakes: str(c.stakes, ''),
      room_hint: typeof c.room_hint === 'string' ? c.room_hint : undefined,
      tab_hint: typeof c.tab_hint === 'string' ? c.tab_hint : undefined,
    });
  }
  return out.sort((a, b) => (URGENCY_RANK[a.urgency] - URGENCY_RANK[b.urgency]) || (a.days_left - b.days_left));
}

/** 危机进度百分比（0–100）。 */
export function crisisPct(c: Crisis): number {
  return Math.max(0, Math.min(100, (c.progress / Math.max(1, c.target)) * 100));
}

/** 轻躁狂 / 躁狂：演说与朱笔督办威力 +30%，但睡眠债与自大涨得更快。 */
export function isElevated(ep: Episode): boolean {
  return ep === 'hypomania' || ep === 'mania';
}

/** 抑郁 / 混合：办公时间 −1（保底 1 小时），但识破假情报 +25%。 */
export function isLow(ep: Episode): boolean {
  return ep === 'depression' || ep === 'mixed';
}

/** 演说 / 督办的威力系数：轻躁狂 ×1.30。 */
export function boostOf(s: State | null | undefined): number {
  return s && isElevated(s.mind.episode) ? 1.3 : 1;
}

/** 后端没给 play_effects 时，按相位与睡眠债推一套（契约 2.4 的真实规则）。 */
export function fallbackPlayEffects(m: Mind): PlayEffect[] {
  const out: PlayEffect[] = [];
  const ep = m.episode;
  if (isElevated(ep)) {
    out.push({ tone: 'good', text: '轻躁狂：本段办公 +1 小时，演说与朱笔督办威力 +30%' });
    out.push({ tone: 'warn', text: '睡眠债累积更快：再这样熬下去，低落会来得更早' });
    out.push({ tone: 'bad', text: '自大盲区：你看到的情报可信度偏高，当心轻信假料' });
  } else if (isLow(ep)) {
    out.push({ tone: 'warn', text: '低落：本段办公 −1 小时（保底 1 小时）' });
    out.push({ tone: 'good', text: '冷酷清醒：识破假情报 +25%，自大偏置清零' });
    out.push({ tone: 'good', text: '克莱门汀、查特韦尔与莫兰的宽慰更管用' });
  } else if (ep === 'prodrome_mania') {
    out.push({ tone: 'warn', text: '躁狂前驱：再熬两晚就要飘起来，睡眠债会翻倍' });
    out.push({ tone: 'good', text: '劲头正在上来：演说与朱笔督办会比平时更响' });
  } else if (ep === 'prodrome_depression') {
    out.push({ tone: 'warn', text: '抑郁前驱：低落正在逼近，办公效率要掉' });
    out.push({ tone: 'good', text: '还没陷进去：现在睡一觉、见见家人，代价最小' });
  } else if (ep === 'psychotic') {
    out.push({ tone: 'bad', text: '精神病性：判断力不可靠，批示与训令都会走样' });
    out.push({ tone: 'bad', text: '立刻找莫兰：再拖下去，连你自己都分不清真假' });
  } else {
    out.push({ tone: 'good', text: '心绪平稳：批示与提案按常态落地，不偏不倚' });
    out.push({ tone: 'warn', text: '没有加成也没有盲区：想放大战果，只能靠朱笔督办' });
  }
  if (m.sleep_debt >= 4) {
    out.push({ tone: 'bad', text: `睡眠债 ${m.sleep_debt.toFixed(1)} 小时：认知下降，批示容易走样` });
  }
  return out;
}

/** 双相玩法效应：后端 mind.play_effects 优先，缺失时按相位兜底。 */
export function playEffectsOf(s: State | null | undefined): PlayEffect[] {
  const raw = s?.mind?.play_effects;
  if (Array.isArray(raw) && raw.length) {
    const out: PlayEffect[] = [];
    for (const e of raw) {
      if (!e || typeof e !== 'object' || typeof e.text !== 'string' || !e.text) continue;
      const tone = e.tone === 'good' || e.tone === 'warn' || e.tone === 'bad' ? e.tone : 'warn';
      out.push({ tone, text: e.text });
    }
    if (out.length) return out;
  }
  return s?.mind ? fallbackPlayEffects(s.mind) : [];
}

// ============================================================================
// V4（docs/23 契约）：每日红签 / 战况透明 / 首要生死簿 / 调防 / 内阁交易 / 丘吉尔奇谋 / 性格共振
// 规则与 V2 一致：后端给了就用后端的；旧档、旧后端、mock 缺字段时按契约默认值兜底，
// 界面永远画得出来，绝不因为缺字段而崩或空白。
// ============================================================================

/** 每天 08:00 重置的红签张数（契约 1.1） */
export const SLIP_MAX = 2;
/** 贴一张红签要花的政权资本（契约 1.1） */
export const SLIP_COST_CAPITAL = 1;
/** 地图上「失守 / 光复」闪边保留几天（契约二.1：近 3 天） */
export const TERRITORY_WINDOW_DAYS = 3;
/** 私下政治承诺的期限（契约 1.4） */
export const DEAL_DAYS = 14;
/** 同时最多背几个未兑现承诺（契约 1.4） */
export const DEAL_MAX_ACTIVE = 2;

/** 今日红签余量：旧快照没有这个字段时按满额兜底。 */
export function actionSlipsOf(s: State | null | undefined): { left: number; max: number } {
  const max = Math.max(1, Math.round(num(s?.action_slips_max, SLIP_MAX)));
  const left = Math.max(0, Math.min(max, Math.round(num(s?.action_slips_left, max))));
  return { left, max };
}

/** 红签能不能贴在这份呈文上：后端 allow_action_slip 优先；缺失时按语义兜底（家书 / 医嘱 / 质询 / 辞呈一律不行）。 */
export function allowsActionSlip(b: BoxItem | null | undefined): boolean {
  if (!b) return false;
  if (typeof b.allow_action_slip === 'boolean') return b.allow_action_slip;
  if (typeof b.allow_styles === 'boolean') return b.allow_styles;
  if (b.kind === 'family' || b.kind === 'doctor' || b.kind === 'letter') return false;
  if (/^sub_(family|doctor|letter)/.test(b.id)) return false;
  const text = `${b.title} ${b.from} ${b.kind}`;
  if (/家书|短笺|医嘱|莫兰|质询|辞呈|辞职|私人|来电|查特韦尔/.test(text)) return false;
  return true;
}

/** 一份呈文能不能贴红签 + 贴不了的原因（给界面直接用）。 */
export function slipBlockReason(s: State | null | undefined, b: BoxItem | null | undefined): string | null {
  if (!b) return '这份文件已经不在盒子里了';
  if (!allowsActionSlip(b)) return '这份文件不是执行类政务，不能贴「本日办结」红签';
  const { left } = actionSlipsOf(s);
  if (left < 1) return '今天的 2 张红签已经用完';
  if (num(s?.headline?.political_capital, 0) < SLIP_COST_CAPITAL) return `贴红签要 ${SLIP_COST_CAPITAL} 点政权资本，现在不够`;
  return null;
}

// ---- 战报 ----

const ALLIED_OWNERS = new Set(['GBR', 'FRA', 'BEL', 'NLD', 'POL', 'GRE', 'NOR', 'DEN', 'YUG', 'SOV', 'USA', 'VIC', 'EGY', 'IRQ']);
const AXIS_OWNERS = new Set(['GER', 'ITA', 'JPN', 'HUN', 'ROM', 'BUL', 'FIN']);

function regionName(s: State, id: string): string {
  return s.war.regions.find((r) => r.id === id)?.name ?? id;
}

/** 区域 → 战区（与 MapCanvas 的前缀表保持一致的前端兜底）。 */
const REGION_THEATER: [string[], string][] = [
  [['uk_', 'eire', 'is', 'fo'], 'home'],
  [['fr_', 'be_', 'nl_', 'lu', 'de_', 'ch'], 'france'],
  [['no_', 'se_', 'dk', 'fi', 'pl_', 'baltic', 'by', 'ua_'], 'atlantic'],
  [['it_', 'gr_', 'mt', 'gi', 'cy', 'yu_', 'al', 'es_', 'pt', 'tn', 'dz', 'ma'], 'mediterranean'],
  [['eg_', 'ly_', 'sy', 'pa', 'iq', 'ir', 'tr_'], 'middle_east'],
  [['su_', 'sk'], 'eastern'],
];

export function theaterOfRegionId(regionId: string): string | null {
  for (const [prefixes, theaterId] of REGION_THEATER) {
    if (prefixes.some((p) => regionId.startsWith(p))) return theaterId;
  }
  return null;
}

function theaterName(s: State, theaterId: string | null): string | undefined {
  if (!theaterId) return undefined;
  return s.war.theaters.find((t) => t.id === theaterId)?.name;
}

/** 稳定的小哈希：同一个日期永远算出同一组推算数字（不会每帧乱跳）。 */
function dayHash(...parts: string[]): number {
  let h = 2166136261;
  for (const part of parts) {
    for (let i = 0; i < part.length; i++) h = Math.imul(h ^ part.charCodeAt(i), 16777619);
  }
  return Math.abs(h);
}

/** 旧后端没有 bulletin 时：按当前战线与控制者推一份「推算战报」，界面照样画得出来。 */
function deriveBulletin(s: State): Bulletin {
  const date = s.time.date;
  const seed = dayHash(date, String(s.time.day));
  const battles: ActiveBattle[] = [];
  const seen = new Set<string>();
  for (const f of s.war.fronts) {
    if (!f.active) continue;
    for (const id of [f.a, f.b]) {
      if (seen.has(id)) continue;
      seen.add(id);
      const theaterId = theaterOfRegionId(id);
      battles.push({
        region_id: id,
        region_name: regionName(s, id),
        theater_id: theaterId ?? undefined,
        theater_name: theaterName(s, theaterId),
        intensity: Math.max(0.25, Math.min(1, Math.abs(f.progress - 0.5) * 1.6 + 0.35)),
        note: `${regionName(s, f.a)}—${regionName(s, f.b)}一线正在交火`,
      });
    }
  }
  const changes: TerritoryChange[] = [];
  for (const r of s.war.regions) {
    const owner = r.owner;
    const ctrl = r.controller;
    if (owner === ctrl) continue;
    if (ALLIED_OWNERS.has(owner) && AXIS_OWNERS.has(ctrl)) {
      changes.push({ day: s.time.day, date, region_id: r.id, region_name: r.name, from_owner: owner, to_owner: ctrl, fell: true, summary: `${r.name}失守，落入${ctrl === 'ITA' ? '意军' : '德军'}之手` });
    } else if (AXIS_OWNERS.has(owner) && ALLIED_OWNERS.has(ctrl)) {
      changes.push({ day: s.time.day, date, region_id: r.id, region_name: r.name, from_owner: owner, to_owner: ctrl, fell: false, summary: `${r.name}光复，回到我方手中` });
    }
  }
  const casualties = 140 + (seed % 620);
  const civilian = 8 + (seed % 46);
  const enemy = Math.round(casualties * (0.6 + ((seed >> 3) % 40) / 100));
  const sunk = Math.round(((seed >> 5) % 22) * 10) / 10;
  const note = changes.find((c) => c.fell)
    ? `${changes.find((c) => c.fell)!.region_name}失守；${battles.length} 处战线正在激战。`
    : battles.length
      ? `${battles.length} 处战线正在激战，昨日无重大失守。`
      : '昨日前线相对平静。';
  return {
    date,
    casualties_today: casualties,
    casualties_total: Math.round(casualties * Math.max(1, s.time.day + 1)),
    civilian_today: civilian,
    civilian_total: Math.round(civilian * Math.max(1, s.time.day + 1)),
    enemy_losses_today: enemy,
    sunk_today_kt: sunk,
    active_battles: battles,
    territory_changes: changes,
    headline_note: `${note}（按当前战线推算）`,
  };
}

function normalizeBulletin(raw: Bulletin | undefined, s: State): Bulletin {
  const fallback = deriveBulletin(s);
  if (!raw || typeof raw !== 'object') return fallback;
  const battles: ActiveBattle[] = [];
  for (const b of Array.isArray(raw.active_battles) ? raw.active_battles : []) {
    if (!b || typeof b !== 'object' || typeof b.region_id !== 'string' || !b.region_id) continue;
    const theaterId = typeof b.theater_id === 'string' ? b.theater_id : theaterOfRegionId(b.region_id);
    const kind = normalizeBattleKind(b.kind, b.region_id, theaterId);
    const alliedPower = Math.max(0, num(b.allied_power, NaN));
    const axisPower = Math.max(0, num(b.axis_power, NaN));
    const powers = Number.isFinite(alliedPower) && Number.isFinite(axisPower) && alliedPower + axisPower > 0;
    battles.push({
      id: str(b.id, `battle_${b.region_id}`),
      region_id: b.region_id,
      region_name: str(b.region_name, regionName(s, b.region_id)),
      theater_id: theaterId ?? undefined,
      theater_name: str(b.theater_name, theaterName(s, theaterId) ?? ''),
      kind,
      intensity: Math.max(0.1, Math.min(1, num(b.intensity, 0.6))),
      note: typeof b.note === 'string' ? b.note : '',
      status_zh: typeof b.status_zh === 'string' ? b.status_zh : '',
      attacker_name: typeof b.attacker_name === 'string' ? b.attacker_name : '',
      defender_name: typeof b.defender_name === 'string' ? b.defender_name : '',
      allied_power: powers ? alliedPower : undefined,
      axis_power: powers ? axisPower : undefined,
      progress: Number.isFinite(num(b.progress, NaN))
        ? Math.max(0, Math.min(100, num(b.progress, 50)))
        : powers ? Math.round((alliedPower / (alliedPower + axisPower)) * 100) : undefined,
      allied_loss_today: typeof b.allied_loss_today === 'string' ? b.allied_loss_today : '',
      axis_loss_today: typeof b.axis_loss_today === 'string' ? b.axis_loss_today : '',
      modifiers: Array.isArray(b.modifiers) ? b.modifiers.filter((x): x is string => typeof x === 'string' && !!x) : [],
      interventions: normalizeInterventions(b.interventions),
    });
  }
  const changes: TerritoryChange[] = [];
  for (const c of Array.isArray(raw.territory_changes) ? raw.territory_changes : []) {
    if (!c || typeof c !== 'object' || typeof c.region_id !== 'string' || !c.region_id) continue;
    changes.push({
      day: typeof c.day === 'number' && Number.isFinite(c.day) ? c.day : undefined,
      date: typeof c.date === 'string' ? c.date : undefined,
      region_id: c.region_id,
      region_name: str(c.region_name, regionName(s, c.region_id)),
      from_owner: typeof c.from_owner === 'string' ? c.from_owner : undefined,
      to_owner: typeof c.to_owner === 'string' ? c.to_owner : undefined,
      fell: c.fell !== false,
      summary: typeof c.summary === 'string' ? c.summary : '',
    });
  }
  return {
    date: str(raw.date, s.time.date),
    casualties_today: Math.max(0, Math.round(num(raw.casualties_today, fallback.casualties_today))),
    casualties_total: Math.max(0, Math.round(num(raw.casualties_total, fallback.casualties_total))),
    civilian_today: Math.max(0, Math.round(num(raw.civilian_today, fallback.civilian_today))),
    civilian_total: Math.max(0, Math.round(num(raw.civilian_total, fallback.civilian_total))),
    enemy_losses_today: Math.max(0, Math.round(num(raw.enemy_losses_today, fallback.enemy_losses_today))),
    sunk_today_kt: Math.max(0, Math.round(num(raw.sunk_today_kt, fallback.sunk_today_kt) * 10) / 10),
    active_battles: battles,
    territory_changes: changes,
    headline_note: str(raw.headline_note, fallback.headline_note),
  };
}

const BATTLE_KINDS: BattleKind[] = ['land', 'sea', 'air'];

/** 交战类型：后端给了就用；否则按海区 id / 战区推断。 */
function normalizeBattleKind(raw: unknown, regionId: string, theaterId: string | null): BattleKind {
  if (BATTLE_KINDS.includes(raw as BattleKind)) return raw as BattleKind;
  if (regionId.startsWith('sea_')) return 'sea';
  if (theaterId === 'atlantic') return 'sea';
  return 'land';
}

const DEFAULT_INTERVENTIONS: BattleIntervention[] = [
  { id: 'air_support', label: '紧急空军支援', cost_zh: '1 小时 · 战斗机库存 −25', effect_zh: '未来 5 天该战区制空加成 +15%，压低我军伤亡', enabled: true, reason: '' },
  { id: 'rush_supply', label: '红签急运补给', cost_zh: '1 张本日办结 · 政治资本 −1', effect_zh: '立即恢复该战区准备度 +10%、稳住战线 5 天', enabled: true, reason: '' },
  { id: 'hold_order', label: '电令就地死守', cost_zh: '1 小时', effect_zh: '切换该战区为死守要地，阻滞敌军推进', enabled: true, reason: '' },
];

/** 战地干预指令：后端优先；旧后端没给时用契约里的三张卡兜底。 */
function normalizeInterventions(raw: BattleIntervention[] | undefined): BattleIntervention[] {
  const out: BattleIntervention[] = [];
  for (const x of Array.isArray(raw) ? raw : []) {
    if (!x || typeof x !== 'object' || typeof x.id !== 'string' || !x.id) continue;
    out.push({
      id: x.id,
      label: str(x.label, x.id),
      cost_zh: str(x.cost_zh, ''),
      effect_zh: str(x.effect_zh, ''),
      enabled: x.enabled !== false,
      reason: str(x.reason, ''),
    });
  }
  return out.length ? out : DEFAULT_INTERVENTIONS.map((x) => ({ ...x }));
}

/** 白厅每日战报：后端优先，逐字段兜底。 */
export function bulletinOf(s: State | null | undefined): Bulletin | null {
  if (!s) return null;
  return normalizeBulletin(s.bulletin, s);
}

/** 近 3 天的失守 / 光复（地图闪边与战报弹窗都用它）。 */
export function recentTerritoryChanges(s: State | null | undefined, windowDays = TERRITORY_WINDOW_DAYS): TerritoryChange[] {
  const b = bulletinOf(s);
  if (!b || !s) return [];
  const today = s.time.day;
  const out = b.territory_changes.filter((c) => {
    if (typeof c.day === 'number') return today - c.day < windowDays && today - c.day >= 0;
    if (c.date && c.date === s.time.date) return true;
    return false;
  });
  // 同一个区域只留最新的一条
  const byRegion = new Map<string, TerritoryChange>();
  for (const c of out) byRegion.set(c.region_id, c);
  return [...byRegion.values()];
}

/** 今天早上有没有值得弹红点的事：有失守，或者伤亡特别重。 */
export function bulletinNeedsAttention(s: State | null | undefined): boolean {
  const b = bulletinOf(s);
  if (!b) return false;
  if (recentTerritoryChanges(s).some((c) => c.fell)) return true;
  return b.casualties_today >= 700 || b.civilian_today >= 60;
}

// ---- 首要生死簿 ----

const DIRECTIVE_URGENCIES: DirectiveUrgency[] = ['critical', 'high', 'watch'];

function deriveDirective(s: State): Directive | null {
  const crises = crisesOf(s);
  const top = crises[0];
  if (!top) return null;
  const steps: DirectiveStep[] = [
    { label: `去地图室处理「${top.title}」`, room: 'map', tab: top.tab_hint ?? '战区' },
    { label: '调拨预备队支援吃紧战区', room: 'map', tab: '调防' },
    { label: '批复红盒子里的紧急呈文', room: 'map', tab: 'redbox' },
  ];
  return {
    title: `眼下首要：${top.title}`,
    urgency: top.urgency,
    days_left: top.days_left,
    progress: top.progress,
    target: top.target,
    why: top.summary || top.stakes || '这条线现在最要命。',
    steps,
  };
}

/** 眼下头等大事：后端 directive 优先；没有就拿最危急的危机顶上来。 */
export function directiveOf(s: State | null | undefined): Directive | null {
  if (!s) return null;
  const raw = s.directive;
  if (!raw || typeof raw !== 'object' || typeof raw.title !== 'string' || !raw.title) return deriveDirective(s);
  const urgency: DirectiveUrgency = DIRECTIVE_URGENCIES.includes(raw.urgency as DirectiveUrgency) ? (raw.urgency as DirectiveUrgency) : 'high';
  const steps: DirectiveStep[] = [];
  for (const st of Array.isArray(raw.steps) ? raw.steps : []) {
    if (!st || typeof st !== 'object' || typeof st.label !== 'string' || !st.label) continue;
    steps.push({
      label: st.label,
      room: str(st.room, 'map'),
      tab: typeof st.tab === 'string' && st.tab ? st.tab : undefined,
      region_id: typeof st.region_id === 'string' && st.region_id ? st.region_id : undefined,
      box_id: typeof st.box_id === 'string' && st.box_id ? st.box_id : undefined,
    });
  }
  return {
    title: raw.title,
    urgency,
    days_left: Math.max(0, Math.round(num(raw.days_left, 0))),
    progress: num(raw.progress, 0),
    target: Math.max(1, num(raw.target, 100)),
    why: str(raw.why, ''),
    steps: steps.length ? steps : (deriveDirective(s)?.steps ?? []),
  };
}

/** 首要生死簿的进度百分比。 */
export function directivePct(d: Directive): number {
  return Math.max(0, Math.min(100, (d.progress / Math.max(1, d.target)) * 100));
}

// ---- 调防 ----

export const ASSET_ZH: Record<RedeployAsset, string> = { air: '战斗机中队', escorts: '护航驱逐舰', divisions: '战略预备师' };
export const ASSETS: RedeployAsset[] = ['air', 'escorts', 'divisions'];
/** 一次调拨最多带走几支（契约 1.3：amount 1..4） */
export const REDEPLOY_MAX = 4;

const DEFAULT_THEATER_ASSETS: Record<string, { air: number; escorts: number; divisions: number }> = {
  home: { air: 12, escorts: 14, divisions: 8 },
  france: { air: 6, escorts: 4, divisions: 6 },
  atlantic: { air: 3, escorts: 18, divisions: 1 },
  mediterranean: { air: 4, escorts: 8, divisions: 3 },
  middle_east: { air: 3, escorts: 0, divisions: 4 },
};

function deriveDeployment(s: State): Deployment {
  const theaters: DeploymentTheater[] = [];
  for (const t of s.war.theaters) {
    if (t.foreign) continue;
    const preset = DEFAULT_THEATER_ASSETS[t.id];
    if (preset) {
      theaters.push({ id: t.id, name: t.name, ...preset });
      continue;
    }
    const ours = s.war.units.filter((u) => u.owner === 'GBR' && (u.theater === t.id || theaterOfRegionId(u.region) === t.id));
    theaters.push({
      id: t.id,
      name: t.name,
      air: ours.filter((u) => u.type === 'air').length * 3,
      escorts: ours.filter((u) => u.type === 'naval').length * 4,
      divisions: ours.filter((u) => u.type === 'infantry' || u.type === 'armored').length,
    });
  }
  return { theaters, in_transit: [] };
}

function normalizeTransit(raw: TransitItem[] | undefined): TransitItem[] {
  const out: TransitItem[] = [];
  for (const t of Array.isArray(raw) ? raw : []) {
    if (!t || typeof t !== 'object' || typeof t.id !== 'string' || !t.id) continue;
    const asset: RedeployAsset = t.asset === 'air' || t.asset === 'escorts' || t.asset === 'divisions' ? t.asset : 'air';
    out.push({
      id: t.id,
      asset,
      asset_zh: str(t.asset_zh, ASSET_ZH[asset]),
      amount: Math.max(1, Math.round(num(t.amount, 1))),
      from: str(t.from, ''),
      to: str(t.to, ''),
      days_left: Math.max(0, Math.round(num(t.days_left, 1))),
    });
  }
  return out;
}

/** 战略预备队调防沙盘：后端 war.deployment 优先；没有就按战区推一份。 */
export function deploymentOf(s: State | null | undefined): Deployment {
  if (!s) return { theaters: [], in_transit: [] };
  const raw = s.war.deployment;
  if (!raw || typeof raw !== 'object' || !Array.isArray(raw.theaters) || !raw.theaters.length) return deriveDeployment(s);
  const theaters: DeploymentTheater[] = [];
  for (const t of raw.theaters) {
    if (!t || typeof t !== 'object' || typeof t.id !== 'string' || !t.id) continue;
    theaters.push({
      id: t.id,
      name: str(t.name, s.war.theaters.find((x) => x.id === t.id)?.name ?? t.id),
      air: Math.max(0, Math.round(num(t.air, 0))),
      escorts: Math.max(0, Math.round(num(t.escorts, 0))),
      divisions: Math.max(0, Math.round(num(t.divisions, 0))),
    });
  }
  return { theaters, in_transit: normalizeTransit(raw.in_transit) };
}

/** 抽走某个战区的某支部队会立刻带来什么风险（契约 1.3：拆东墙补西墙）。 */
export function redeployRisk(fromTheater: string, asset: RedeployAsset): string {
  if (asset === 'air' && fromTheater === 'home') return '本土防空立刻吃紧：制空权与伦敦的防空洞都要悬着心。';
  if (asset === 'escorts' && fromTheater === 'atlantic') return '大西洋护航抽空：每周商船沉没会抬头，进口与开工率跟着掉。';
  if (asset === 'escorts' && fromTheater === 'home') return '本土近海护航变薄：海峡船团要自己扛狼群。';
  if (asset === 'divisions' && fromTheater === 'home') return '本土预备师被抽走：海岸线只剩新兵，登陆警报来了没人顶。';
  if (asset === 'air') return '抽走空军中队的战区：制空与侦察会松一截。';
  if (asset === 'escorts') return '抽走护航舰的战区：船团要减员或改期。';
  return '抽走预备师的战区：前线一旦被突破就没有预备队顶上去。';
}

// ---- 内阁私下交易 ----

const DEAL_TEMPLATES: DealOption[] = [
  { id: 'labour_budget', label: '工党预算承诺', desc: '答应贝文与工党：下一笔劳工与配给预算优先过会。', target_hint: '批过劳工 / 配给 / 工资类呈文或提案', cost_note: '1 小时 · 14 天内兑现' },
  { id: 'air_priority', label: '空军优先拨款', desc: '答应空军部与道丁：战斗机与雷达优先拨款。', target_hint: '批过空军 / 雷达 / 战斗机类呈文或提案', cost_note: '1 小时 · 14 天内兑现' },
  { id: 'navy_escort', label: '海军护航加码', desc: '答应庞德与海军部：护航舰与船坞优先排产。', target_hint: '批过护航 / 商船 / 船坞类呈文或提案', cost_note: '1 小时 · 14 天内兑现' },
  { id: 'cabinet_voice', label: '内阁发言权', desc: '答应主和派与后座议员：给他们在内阁里把话说完的席位。', target_hint: '批过外交 / 和谈 / 内阁类呈文或提案', cost_note: '1 小时 · 14 天内兑现' },
];

function normalizeDeals(raw: CabinetDeal[] | undefined): CabinetDeal[] {
  const out: CabinetDeal[] = [];
  for (const d of Array.isArray(raw) ? raw : []) {
    if (!d || typeof d !== 'object' || typeof d.id !== 'string' || !d.id) continue;
    out.push({
      id: d.id,
      person: str(d.person, ''),
      person_name: str(d.person_name, d.person ?? ''),
      promise: str(d.promise, ''),
      promise_zh: str(d.promise_zh, d.promise ?? ''),
      days_left: Math.max(0, Math.round(num(d.days_left, 0))),
      reward_zh: str(d.reward_zh, ''),
      penalty_zh: str(d.penalty_zh, ''),
      fulfilled: d.fulfilled === true,
    });
  }
  return out;
}

function normalizeDealOptions(raw: DealOption[] | undefined): DealOption[] {
  const out: DealOption[] = [];
  for (const o of Array.isArray(raw) ? raw : []) {
    if (!o || typeof o !== 'object' || typeof o.id !== 'string' || !o.id) continue;
    const tpl = DEAL_TEMPLATES.find((t) => t.id === o.id);
    out.push({
      id: o.id,
      label: str(o.label, tpl?.label ?? o.id),
      desc: str(o.desc, tpl?.desc ?? ''),
      target_hint: str(o.target_hint, tpl?.target_hint ?? ''),
      cost_note: str(o.cost_note, tpl?.cost_note ?? ''),
    });
  }
  // 后端没给模板时用契约里的四张卡兜底
  if (!out.length) return DEAL_TEMPLATES.map((t) => ({ ...t }));
  for (const tpl of DEAL_TEMPLATES) if (!out.some((o) => o.id === tpl.id)) out.push({ ...tpl });
  return out;
}

/** 内阁私下交易：后端 cabinet 优先；缺字段时补齐契约里的四张交易模板。 */
export function cabinetOf(s: State | null | undefined): CabinetState {
  const raw = s?.cabinet;
  return {
    deals_active: normalizeDeals(raw?.deals_active),
    deal_options: normalizeDealOptions(raw?.deal_options),
  };
}

// ---- 丘吉尔奇谋 ----

const GAMBIT_CARDS: Omit<Gambit, 'available' | 'reason'>[] = [
  {
    id: 'norway_raid', title: '强袭挪威北港', hours: 3, capital: 3, cooldown_days: 21,
    desc: '趁德国人把舰队压在挪威北港，派突击队与驱逐舰去撬开他们的补给线。',
    risk_note: '参谋长布鲁克与庞德会大怒；失败要掉下院支持',
    reward_note: '大推战区危机，重创敌军护航与补给',
  },
  {
    id: 'balkans_flank', title: '巴尔干软肋突袭', hours: 3, capital: 4, cooldown_days: 28,
    desc: '在希腊与南斯拉夫之间撕开一道口子，把德军的侧翼拽离东线。',
    risk_note: '战线拉得太长，预备师与补给都要被摊薄',
    reward_note: '战区危机大推进，敌军在多条战线上分散',
  },
  {
    id: 'berlin_night_raid', title: '深夜直扑柏林', hours: 4, capital: 5, cooldown_days: 30,
    desc: '把轰炸机大队全部压上去，夜里直扑柏林——让德国人知道伦敦不是唯一挨炸的城市。',
    risk_note: '本土防空被抽空，飞行员与飞机的损失会很难看',
    reward_note: '国家意志暴涨，敌军士气与后方大乱',
  },
  {
    id: 'habakkuk_carrier', title: '冰山航母秘案', hours: 4, capital: 4, cooldown_days: 40,
    desc: '把一座冰山凿成航空母舰，拖到大西洋中央当不沉的机场。',
    risk_note: '荒唐到极点：海军部会以为我疯了，失败就是全世界的笑柄',
    reward_note: '大西洋护航能力暴涨，狼群无处可藏',
  },
];

/** 奇谋解锁门槛（契约 1.5）：轻躁狂 / 躁狂 / 躁狂前驱，或激活度 >= 0.72。 */
export function gambitGateOpen(m: Mind | null | undefined): boolean {
  if (!m) return false;
  if (m.episode === 'hypomania' || m.episode === 'mania' || m.episode === 'prodrome_mania') return true;
  return num(m.activation, 0) >= 0.72;
}

/** 奇谋为什么现在发动不了（给灰显的卡片写清门槛）。 */
export function gambitGateReason(m: Mind | null | undefined): string {
  const ep = m?.episode;
  if (ep === 'hypomania' || ep === 'mania') return '';
  if (ep === 'prodrome_mania') return '';
  return `需要轻躁狂 / 躁狂 / 躁狂前驱，或激活度 ≥ 72%（现在 ${Math.round(num(m?.activation, 0) * 100)}%）`;
}

/** 丘吉尔奇谋：后端 desk.gambits 优先；缺字段时按契约四张卡 + 当前心境门槛兜底。 */
export function gambitsOf(s: State | null | undefined): Gambit[] {
  const given = Array.isArray(s?.desk?.gambits) ? s!.desk!.gambits! : [];
  const gateOpen = gambitGateOpen(s?.mind);
  const gateReason = gambitGateReason(s?.mind);
  const byId = new Map(given.filter((g) => g && typeof g.id === 'string').map((g) => [g.id, g]));
  const out: Gambit[] = GAMBIT_CARDS.map((def) => {
    const g = byId.get(def.id);
    if (!g) return { ...def, available: gateOpen, reason: gateOpen ? '' : gateReason };
    const available = g.available === true;
    return {
      id: def.id,
      title: str(g.title, def.title),
      desc: str(g.desc, def.desc),
      hours: Math.max(0, num(g.hours, def.hours)),
      capital: Math.max(0, num(g.capital, def.capital)),
      cooldown_days: Math.max(0, Math.round(num(g.cooldown_days, def.cooldown_days))),
      available,
      reason: typeof g.reason === 'string' && g.reason ? g.reason : (available ? '' : gateReason),
      risk_note: str(g.risk_note, def.risk_note),
      reward_note: str(g.reward_note, def.reward_note),
      cooldown_left: typeof g.cooldown_left === 'number' ? Math.max(0, Math.round(g.cooldown_left)) : undefined,
      window: typeof g.window === 'string' && g.window.trim() ? g.window : undefined,
    };
  });
  for (const g of given) {
    if (!g || typeof g.id !== 'string' || out.some((o) => o.id === g.id)) continue;
    out.push({
      id: g.id,
      title: str(g.title, g.id),
      desc: str(g.desc, ''),
      hours: Math.max(0, num(g.hours, 2)),
      capital: Math.max(0, num(g.capital, 2)),
      cooldown_days: Math.max(0, Math.round(num(g.cooldown_days, 20))),
      available: g.available === true,
      reason: typeof g.reason === 'string' ? g.reason : '',
      risk_note: str(g.risk_note, ''),
      reward_note: str(g.reward_note, ''),
      cooldown_left: typeof g.cooldown_left === 'number' ? Math.max(0, Math.round(g.cooldown_left)) : undefined,
      window: typeof g.window === 'string' && g.window.trim() ? g.window : undefined,
    });
  }
  return out;
}

// ---- 丘吉尔好恶 / 选项性格与心境共振 ----

/** 天生合拍名单（契约 1.6） */
const FAVORED_IDS = new Set(['clementine', 'mary', 'sarah', 'beaverbrook', 'eden', 'lindemann', 'ismay', 'colville', 'brooke', 'roosevelt']);
/** 天生厌烦名单（契约 1.6） */
const DISLIKED_IDS = new Set(['halifax', 'chamberlain', 'cripps', 'simon', 'hoare']);

export const FEEL_ZH: Record<ChurchillFeel, string> = {
  favored: '合得来 · 谈完舒坦',
  neutral: '公事公办',
  disliked: '不对付 · 陪笑脸要憋火',
  self: '首相 · 本人',
};

/** 丘吉尔对一个人的真实好恶：后端字段优先；缺失时按契约的天生名单 + 信任 / 怨气动态叠加。 */
export function feelOf(p: Person | null | undefined, s?: State | null): { feel: ChurchillFeel; zh: string } {
  if (!p) return { feel: 'neutral', zh: FEEL_ZH.neutral };
  // 丘吉尔本人：没有好恶，也不允许任何自我互动（契约 24 §3.4）
  if (p.id === 'churchill' || p.churchill_feel === 'self') return { feel: 'self', zh: FEEL_ZH.self };
  const raw = p.churchill_feel;
  if (raw === 'favored' || raw === 'neutral' || raw === 'disliked') {
    return { feel: raw, zh: str(p.churchill_feel_zh, FEEL_ZH[raw]) };
  }
  const trust = num(p.trust, 50);
  const resentment = num(p.resentment, 0);
  // 布鲁克：1942 年之后才谈得上合得来
  const brookeEarly = p.id === 'brooke' && !!s && s.time.date < '1942-01-01';
  let feel: ChurchillFeel = 'neutral';
  if (DISLIKED_IDS.has(p.id) || trust < 42 || resentment >= 28) feel = 'disliked';
  else if ((FAVORED_IDS.has(p.id) && !brookeEarly) || (trust >= 70 && resentment < 20)) feel = 'favored';
  return { feel, zh: FEEL_ZH[feel] };
}

/** 好恶徽章的样式档（界面直接用）。 */
export function feelTone(feel: ChurchillFeel): 'good' | 'mute' | 'bad' {
  return feel === 'favored' ? 'good' : feel === 'disliked' ? 'bad' : 'mute';
}

/** 这个人是不是丘吉尔本人（本人不显示好恶徽章、不进交易名单）。 */
export function isChurchill(p: Person | null | undefined): boolean {
  return !!p && p.id === 'churchill';
}

export const TONE_ZH: Record<OptionTone, string> = {
  bold: '强硬拍板',
  polite: '陪笑妥协',
  warm: '温情',
  bureaucratic: '繁文缛节',
};

const TONES: OptionTone[] = ['bold', 'polite', 'warm', 'bureaucratic'];

/** 选项的性格倾向：后端优先；缺失时按文案推断。 */
export function optionToneOf(o: BoxOption | null | undefined, item?: BoxItem | null): OptionTone {
  if (o && TONES.includes(o.tone as OptionTone)) return o.tone as OptionTone;
  const text = `${o?.label ?? ''} ${o?.hint ?? ''} ${item?.title ?? ''}`;
  if (/家书|短笺|妻|女儿|儿子|克莱门汀|回信|陪|谢|慰|温情|团聚/.test(text)) return 'warm';
  if (/谈|协商|试探|委婉|请|安抚|妥协|和解|让步|客气/.test(text)) return 'polite';
  if (/驳回|压下|搁置|暂不|缓|只拨|减|按章|程序|研究|照旧|留预备队|坚守/.test(text)) return 'bureaucratic';
  return 'bold';
}

const FACTION_HINTS: [RegExp, string][] = [
  [/军|战区|空袭|反击|装备|护航|船|前线|敦刻尔克/, '军方'],
  [/拨款|预算|资本|贷款|税|财政|镑/, '财政部'],
  [/工|罢工|码头|配给|工资|劳工/, '工党'],
  [/美|苏|外交|谈判|墨索里尼|华盛顿/, '外交部'],
  [/家|妻|女|子|信|查特韦尔/, '家人'],
  [/医|睡|健康|莫兰/, '莫兰医生'],
  [/空|雷达|战斗机|轰炸/, '空军部'],
  [/海|潜艇|狼群|吨位/, '海军部'],
];

function factionsOf(text: string): string[] {
  const out: string[] = [];
  for (const [re, zh] of FACTION_HINTS) if (re.test(text) && !out.includes(zh)) out.push(zh);
  return out.slice(0, 3);
}

const LIMITING = /驳回|拒绝|压下|暂不|不回应|搁置|缓一缓|只拨|减|算了|不花|暂缓|保留|留预备队|坚守|先谈/;

/** 选项的赞成 / 反对阵营：后端优先；缺失时按呈文主题与选项方向推一套（界面明牌用）。 */
export function optionSidesOf(o: BoxOption | null | undefined, item?: BoxItem | null): { pros: string[]; cons: string[] } {
  if (o && Array.isArray(o.pros) && Array.isArray(o.cons) && (o.pros.length || o.cons.length)) {
    return { pros: o.pros.filter((x) => typeof x === 'string' && x), cons: o.cons.filter((x) => typeof x === 'string' && x) };
  }
  const text = `${item?.title ?? ''} ${item?.from ?? ''} ${o?.label ?? ''} ${o?.hint ?? ''}`;
  const groups = factionsOf(text);
  const limiting = LIMITING.test(`${o?.label ?? ''} ${o?.hint ?? ''}`);
  if (limiting) {
    return { pros: ['财政部'], cons: groups.length ? groups.filter((g) => g !== '财政部') : ['主管阁员'] };
  }
  const pros = groups.length ? groups : ['主管阁员'];
  const cons = pros.includes('财政部') ? ['反对党后排'] : ['财政部'];
  return { pros, cons };
}

/** 选项与丘吉尔当下心境的共振：后端 mood_fit 优先；缺失时按性格倾向 + 当前相位推。 */
export function optionMoodOf(o: BoxOption | null | undefined, item: BoxItem | null | undefined, s: State | null | undefined): { fit: MoodFit; note: string } {
  const raw = o?.mood_fit;
  if (raw === 'match' || raw === 'clash' || raw === 'neutral') {
    const fallbackNote = raw === 'match' ? '正合心意 · 痛快解压' : raw === 'clash' ? '违背脾气 · 忍下来会憋火涨压' : '';
    return { fit: raw, note: str(o?.mood_fit_note, fallbackNote) };
  }
  const tone = optionToneOf(o, item);
  const ep = s?.mind?.episode;
  const low = ep === 'depression' || ep === 'mixed';
  if (tone === 'polite') return { fit: 'clash', note: '违背脾气 · 忍下来会憋火涨压' };
  if (tone === 'bold') return low
    ? { fit: 'clash', note: '抑郁期硬撑强硬 · 额外耗精力' }
    : { fit: 'match', note: '正合心意 · 痛快解压' };
  if (tone === 'warm') return { fit: 'match', note: '正合心意 · 痛快解压' };
  return { fit: 'neutral', note: '' };
}

/** 把 V4 字段补齐写回状态：旧档 / 旧后端 / mock 读进来都不会缺字段。 */
export function normalizeV4State(s: State): State {
  const { left, max } = actionSlipsOf(s);
  s.action_slips_max = max;
  s.action_slips_left = left;
  s.bulletin = bulletinOf(s) ?? undefined;
  s.directive = directiveOf(s) ?? undefined;
  s.cabinet = cabinetOf(s);
  if (s.war) {
    s.war.deployment = deploymentOf(s);
    for (const t of s.war.theaters ?? []) {
      if (!Array.isArray(t.allowed_postures) || !t.allowed_postures.length) t.allowed_postures = allowedPosturesOf(t, s);
      if (typeof t.unit_label !== 'string' || !t.unit_label) t.unit_label = unitLabelOf(t);
      if (typeof t.threat_zh !== 'string' || !t.threat_zh) t.threat_zh = threatOf(t).zh;
      if (!Array.isArray(t.region_ids) || !t.region_ids.length) t.region_ids = theaterRegionsOf(t, s).ids;
      if (typeof t.regions_zh !== 'string' || !t.regions_zh) t.regions_zh = theaterRegionsOf(t, s).zh;
    }
  }
  if (s.desk) s.desk.gambits = gambitsOf(s);
  for (const p of s.people ?? []) {
    if (p.churchill_feel !== 'favored' && p.churchill_feel !== 'neutral' && p.churchill_feel !== 'disliked' && p.churchill_feel !== 'self') {
      const f = feelOf(p, s);
      p.churchill_feel = f.feel;
      p.churchill_feel_zh = f.zh;
    } else if (!p.churchill_feel_zh) {
      p.churchill_feel_zh = FEEL_ZH[p.churchill_feel];
    }
  }
  // 无驻军的战区不产生任何需要玩家选择的条目：红盒子里与该战区相关的呈文
  // （后端在战区还有兵时递上来的，战区陷落后还留在盒子里）整条降级成一条不可操作、
  // 没有按钮的信息条——不删掉，让玩家看得见"这件事不用你批"。
  for (const b of s.box ?? []) {
    const theaterId = boxTheaterId(b);
    if (!theaterId) continue;
    const theater = (s.war?.theaters ?? []).find((t) => t.id === theaterId);
    if (!theater || !isTheaterVacant(theater)) continue;
    const occupied = isTheaterOccupied(theater);
    b.options = [];
    b.requires_decision = false;
    b.allow_action_slip = false;
    b.urgent = false;
    b.title = `${theater.name}战区：暂无驻军`;
    b.preview = occupied ? '敌军占领中，等待反攻窗口。这份呈文无需批示。' : '该地区已无交战。这份呈文无需批示。';
    b.body = (occupied
      ? `${theater.name}战区已无我方部队，敌军占领中，等待反攻窗口。`
      : `${theater.name}战区已无我方部队，该地区已无交战。`) + '没有驻军就没有可下的训令：这份呈文留作备案，不需要批示。';
  }
  for (const b of s.box ?? []) {
    if (typeof b.allow_action_slip !== 'boolean') b.allow_action_slip = allowsActionSlip(b);
    for (const o of b.options ?? []) {
      if (!Array.isArray(o.impact) || !o.impact.length) o.impact = impactsOf(o, b);
      if (typeof o.disabled !== 'boolean') o.disabled = false;
      if (typeof o.disabled_reason !== 'string') o.disabled_reason = '';
      const sides = optionSidesOf(o, b);
      if (!Array.isArray(o.pros)) o.pros = sides.pros;
      if (!Array.isArray(o.cons)) o.cons = sides.cons;
      if (!o.tone) o.tone = optionToneOf(o, b);
      if (!o.mood_fit) o.mood_fit = optionMoodOf(o, b, s).fit;
      if (typeof o.mood_fit_note !== 'string') o.mood_fit_note = optionMoodOf(o, b, s).note;
    }
  }
  return normalizeBandsState(s);
}

// ============================================================================
// 契约 24：红盒子效果胶囊 / 战区 4 档动态姿态 / 战地干预
// 规则统一：后端给了就用后端的；旧后端、旧存档、mock 缺字段时按契约规则推一套，
// 界面永远画得出来，绝不因为缺字段而空白或崩。
// ============================================================================

/** 4 档姿态（契约 24 §2.1）：稳守整备 / 死守要地 / 主动攻势 / 有序撤退。 */
export const POSTURE_IDS: PostureId[] = ['defend', 'hold', 'attack', 'retreat'];

/** 旧存档的 6 档姿态 → 4 档。 */
export function normalizePostureId(raw: unknown): PostureId {
  if (raw === 'counter' || raw === 'all_out' || raw === 'attack') return 'attack';
  if (raw === 'hold') return 'hold';
  if (raw === 'retreat') return 'retreat';
  return 'defend';
}

const POSTURE_LABELS: Record<string, Record<PostureId, string>> = {
  atlantic: { defend: '分散护航', hold: '护航死守', attack: '主动猎潜', retreat: '收缩航线' },
  home: { defend: '防空整备', hold: '全国戒备', attack: '主动攻势', retreat: '有序撤退' },
};
const POSTURE_LABELS_DEFAULT: Record<PostureId, string> = {
  defend: '稳守整备', hold: '死守要地', attack: '主动攻势', retreat: '有序撤退',
};

/** 某个战区某一档姿态的中文名。 */
export function postureLabelOf(theaterId: string, id: PostureId): string {
  return POSTURE_LABELS[theaterId]?.[id] ?? POSTURE_LABELS_DEFAULT[id];
}

const POSTURE_EFFECTS: Record<string, Record<PostureId, string>> = {
  atlantic: {
    defend: '商船队分散走：风险均摊，护航损耗最低',
    hold: '死保吨位：沉船减少，但护航舰准备度天天掉',
    attack: '压低 U 艇威胁与沉船，损耗翻倍',
    retreat: '省护航舰损耗，但进口吨位骤降',
  },
  home: {
    defend: '稳步恢复准备度，消耗最低',
    hold: '大幅压低空袭平民伤亡，略耗补给与准备',
    attack: '抢夺控制权、提振国民意志，伤亡翻倍',
    retreat: '大幅降低伤亡并回收准备度，代价是让出控制',
  },
};
const POSTURE_EFFECTS_DEFAULT: Record<PostureId, string> = {
  defend: '稳步恢复准备度，消耗最低',
  hold: '阻滞敌军推进，但每日多耗伤亡、装备与准备度',
  attack: '抢夺控制权、提振国民意志，伤亡与装备消耗翻倍',
  retreat: '大幅降低每日伤亡并回收准备度，代价是加速让出控制',
};

/** 战区的敌我兵力：后端优先，缺失时用 strength 当我方、0 当敌方。 */
export function theaterStrengthOf(t: Theater | null | undefined): { allied: number; enemy: number } {
  if (!t) return { allied: 0, enemy: 0 };
  return { allied: Math.max(0, num(t.allied_strength, t.strength ?? 0)), enemy: Math.max(0, num(t.enemy_strength, 0)) };
}

/** vacant 阈值：与 core/src/war.cpp 的 theater_forces / threat level "vacant" 一致（allied <= 0.05）。 */
export const VACANT_EPS = 0.05;

/**
 * 这个战区是不是「没有我方驻军」。
 * 判定只看一件事：我方兵力（陆战区按师、大西洋按护航编队）<= 0.05。
 * 外国战区本来就不能下训令，不算在内。
 */
export function isTheaterVacant(t: Theater | null | undefined): boolean {
  if (!t || t.foreign) return false;
  return theaterStrengthOf(t).allied <= VACANT_EPS;
}

/** 战区是否已被敌军占领（无我方部队且有敌军）。 */
export function isTheaterOccupied(t: Theater | null | undefined): boolean {
  return isTheaterVacant(t) && theaterStrengthOf(t).enemy > VACANT_EPS;
}

/** 红盒子里由战区局势生成的呈文：sub_orders_ / sub_theater_ / sub_offensive_ + 战区 id。 */
const BOX_THEATER_PREFIXES = ['sub_orders_', 'sub_theater_', 'sub_offensive_'];

export function boxTheaterId(b: BoxItem | null | undefined): string | null {
  if (!b || typeof b.id !== 'string') return null;
  for (const prefix of BOX_THEATER_PREFIXES) if (b.id.startsWith(prefix)) return b.id.slice(prefix.length);
  return null;
}

const THREAT_LEVELS: ThreatLevel[] = ['critical', 'tense', 'active', 'calm', 'vacant'];
export const THREAT_ZH: Record<ThreatLevel, string> = {
  critical: '极危', tense: '吃紧', active: '交战', calm: '平稳', vacant: '暂无驻军',
};

/** 威胁等级与徽章文字。 */
export function threatOf(t: Theater | null | undefined): { level: ThreatLevel; zh: string } {
  if (!t) return { level: 'calm', zh: THREAT_ZH.calm };
  const { allied, enemy } = theaterStrengthOf(t);
  const contact = t.has_contact ?? enemy > 0.05;
  let level: ThreatLevel;
  if (THREAT_LEVELS.includes(t.threat_level as ThreatLevel)) level = t.threat_level as ThreatLevel;
  else if (!contact && allied <= 0.05) level = 'vacant';
  else if (t.control < 0.35) level = 'critical';
  else if (t.control < 0.55) level = 'tense';
  else if (contact) level = 'active';
  else level = 'calm';
  const fallback = level === 'vacant' ? '暂无驻军 · 等待反攻窗口' : THREAT_ZH[level];
  return { level, zh: str(t.threat_zh, fallback) };
}

/** 兵力口径：大西洋报护航舰队编队数，陆战区报师数。 */
export function unitLabelOf(t: Theater | null | undefined): string {
  if (!t) return '—';
  if (typeof t.unit_label === 'string' && t.unit_label) return t.unit_label;
  const { allied } = theaterStrengthOf(t);
  if (t.is_naval || t.id === 'atlantic') return `${Math.round(allied)} 支护航舰队`;
  return `${allied.toFixed(1)} 师`;
}

/** 战区管辖的地区：后端 region_ids 优先；否则按区域前缀与驻军归属推。 */
export function theaterRegionsOf(t: Theater | null | undefined, s?: State | null): { ids: string[]; zh: string } {
  if (!t) return { ids: [], zh: '' };
  const ids: string[] = [];
  const push = (id: string): void => { if (id && !ids.includes(id)) ids.push(id); };
  if (Array.isArray(t.region_ids)) for (const id of t.region_ids) if (typeof id === 'string') push(id);
  if (!ids.length && s) {
    for (const r of s.war.regions) if (theaterOfRegionId(r.id) === t.id) push(r.id);
    for (const u of s.war.units) if ((u.theater ?? theaterOfRegionId(u.region ?? '')) === t.id) push(u.region);
  }
  let zh = typeof t.regions_zh === 'string' ? t.regions_zh : '';
  if (!zh && s) {
    const names: string[] = [];
    for (const id of ids) {
      const name = regionName(s, id);
      if (name && !names.includes(name)) names.push(name);
      if (names.length >= 3) break;
    }
    zh = names.join(' · ');
  }
  return { ids, zh };
}

/** 4 档动态姿态：后端 allowed_postures 优先；缺字段时按契约规则推一套。 */
export function allowedPosturesOf(t: Theater | null | undefined, s?: State | null): AllowedPosture[] {
  if (!t) return [];
  const byId = new Map<PostureId, AllowedPosture>();
  for (const p of Array.isArray(t.allowed_postures) ? t.allowed_postures : []) {
    if (!p || typeof p !== 'object') continue;
    const id = normalizePostureId(p.id);
    byId.set(id, {
      id,
      label: str(p.label, postureLabelOf(t.id, id)),
      enabled: p.enabled !== false,
      reason: str(p.reason, ''),
      effect_short: str(p.effect_short, ''),
    });
  }
  if (byId.size >= POSTURE_IDS.length) return POSTURE_IDS.map((id) => byId.get(id)!);

  const { allied, enemy } = theaterStrengthOf(t);
  const contact = t.has_contact ?? enemy > 0.05;
  const readiness = num(t.readiness, 0.5);
  const vacant = !contact && allied <= 0.05;
  const naval = t.is_naval === true || t.id === 'atlantic';
  const effects = POSTURE_EFFECTS[t.id] ?? POSTURE_EFFECTS_DEFAULT;
  const reasonOf = (id: PostureId): string => {
    if (vacant) return '暂无驻军 · 等待反攻窗口';
    if (id === 'defend') return '';
    if (id === 'hold') return contact ? '' : '眼下没有接敌，无从死守';
    if (id === 'attack') {
      if (!contact) return t.id === 'home' ? '本土当前无登陆敌军，不能发起地面攻势' : '眼下没有接敌，不能发起攻势';
      if (allied <= 0.05) return '战区没有可用兵力';
      if (readiness < 0.45) return `准备度只有 ${Math.round(readiness * 100)}%，不足 45%`;
      return '';
    }
    if (!contact) return t.id === 'home' ? '本土防线无可退之路' : '眼下没有接敌，无从撤退';
    if (t.control >= 0.65) return `控制度还有 ${Math.round(t.control * 100)}%，还没到要撤的地步`;
    return '';
  };
  return POSTURE_IDS.map((id) => {
    const given = byId.get(id);
    if (given) return given;
    const reason = reasonOf(id);
    return {
      id,
      label: postureLabelOf(t.id, id),
      enabled: !reason,
      reason,
      effect_short: naval || t.id === 'home' ? effects[id] : POSTURE_EFFECTS_DEFAULT[id],
    };
  });
}

// ---- 红盒子选项：效果胶囊与禁用原因 ----

function inferImpactDir(text: string): ImpactDir {
  const t = text.trim();
  if (/^[+＋]/.test(t) || /[\s：:][+＋]\s*\d/.test(t)) return 'up';
  if (/^[-−–—]/.test(t) || /[\s：:][-−–—]\s*\d/.test(t)) return 'down';
  if (/(减少|下降|消耗|损失|恶化|吃紧|扣|掉|涨压|风险|亏|削弱|拖垮)/.test(t)) return 'down';
  if (/(上涨|回升|恢复|改善|稳住|提升|增加|补充|推进|守住|提振|缓和)/.test(t)) return 'up';
  return 'neutral';
}

/** 把后端可能给到的纯字符串效果归一成 { text, dir }。 */
function normalizeImpact(raw: unknown): BoxImpact | null {
  if (typeof raw === 'string') {
    const text = raw.trim();
    return text ? { text, dir: inferImpactDir(text) } : null;
  }
  if (raw && typeof raw === 'object' && typeof (raw as BoxImpact).text === 'string') {
    const text = (raw as BoxImpact).text.trim();
    if (!text) return null;
    const dir = (raw as BoxImpact).dir;
    return { text, dir: dir === 'up' || dir === 'down' || dir === 'neutral' ? dir : inferImpactDir(text) };
  }
  return null;
}

/** 选项的效果胶囊：后端优先；缺失时从提示语里挑出带数字的硬效果兜底。 */
export function impactsOf(o: BoxOption | null | undefined, item?: BoxItem | null): BoxImpact[] {
  const out: BoxImpact[] = [];
  for (const raw of Array.isArray(o?.impact) ? o!.impact! : []) {
    const it = normalizeImpact(raw);
    if (it && !out.some((x) => x.text === it.text)) out.push(it);
    if (out.length >= 5) break;
  }
  if (out.length) return out;
  const hint = `${o?.hint ?? ''}`;
  for (const seg of hint.split(/[，,；;。]/)) {
    const text = seg.trim();
    if (!text || !/[0-9０-９]/.test(text)) continue;
    const it = { text, dir: inferImpactDir(text) };
    if (!out.some((x) => x.text === it.text)) out.push(it);
    if (out.length >= 4) break;
  }
  if (!out.length && item && /训令|战区/.test(`${item.title}`)) out.push({ text: '按当前态势重新部署', dir: 'neutral' });
  return out;
}

/** 这一手现在能不能批 + 不能批的原因。 */
export function optionDisabledOf(o: BoxOption | null | undefined): { disabled: boolean; reason: string } {
  if (!o || o.disabled !== true) return { disabled: false, reason: '' };
  return { disabled: true, reason: str(o.disabled_reason, '这一手现在批不了：前线需要新指令或增援') };
}

// ---- 战地：正在激战的前线 ----

/** 战地 id：后端给了就用，否则按区域 id 兜底。 */
export function battleIdOf(b: ActiveBattle | null | undefined): string {
  if (!b) return '';
  return typeof b.id === 'string' && b.id ? b.id : `battle_${b.region_id}`;
}

/** 正在激战的前线（已归一化，字段齐全）。 */
export function battlesOf(s: State | null | undefined): ActiveBattle[] {
  return bulletinOf(s)?.active_battles ?? [];
}

/** 按 id 找战场；找不到就按区域 id 找。 */
export function battleOf(s: State | null | undefined, id: string | null | undefined): ActiveBattle | null {
  if (!s || !id) return null;
  const list = battlesOf(s);
  return list.find((b) => battleIdOf(b) === id) ?? list.find((b) => b.region_id === id) ?? null;
}

/** 推进度：我方占多少（0..100）。 */
export function battleProgressOf(b: ActiveBattle | null | undefined): number {
  if (!b) return 50;
  if (typeof b.progress === 'number' && Number.isFinite(b.progress)) return Math.max(0, Math.min(100, b.progress));
  const allied = num(b.allied_power, NaN);
  const axis = num(b.axis_power, NaN);
  if (Number.isFinite(allied) && Number.isFinite(axis) && allied + axis > 0) return Math.round((allied / (allied + axis)) * 100);
  return 50;
}

/** 战地修正的方向：带「+」的是加成（绿），其余按劣势（红）明牌列出原因。 */
export function modifierDir(text: string): 'up' | 'down' {
  const t = String(text ?? '');
  const up = /\+\s*\d/.test(t);
  const down = /[−\-–—]\s*\d/.test(t);
  return up && !down ? 'up' : 'down';
}

/** 战地干预指令（后端优先，旧后端用契约三张卡兜底）。 */
export function battleInterventionsOf(b: ActiveBattle | null | undefined): BattleIntervention[] {
  if (!b) return [];
  return Array.isArray(b.interventions) && b.interventions.length ? b.interventions : DEFAULT_INTERVENTIONS.map((x) => ({ ...x }));
}

// ============================================================================
// 时段窗口（window）与档位词（band）
// 规则：后端给了就用后端的；字段缺失（旧后端 / 旧档）时窗口按「随时」，
//       档位先按旧数值推、再没有就取中间档。界面上只有档位词与量条，没有精确概率。
// ============================================================================

/** 不限时段。 */
export const ANY_WINDOW = '随时';

const PHASE_ORDER: Phase[] = ['morning', 'day', 'evening', 'night'];

/** 窗口串归一：缺失 / 空白一律当「随时」。 */
export function windowOf(raw: unknown): string {
  return typeof raw === 'string' && raw.trim() ? raw.trim() : ANY_WINDOW;
}

/** 窗口串列出的时段（「晨·昼」→ [morning, day]；「随时」→ 四个时段）。 */
export function windowPhases(raw: unknown): Phase[] {
  const text = windowOf(raw);
  if (text === ANY_WINDOW) return [...PHASE_ORDER];
  const out: Phase[] = [];
  for (const phase of PHASE_ORDER) {
    if (text.includes(PHASE_SHORT[phase]) || text.includes(phase)) out.push(phase);
  }
  return out.length ? out : [...PHASE_ORDER];
}

/** 眼下是不是在这扇窗口里（后端没给窗口、也不知道当前时段时一律当开着）。 */
export function windowOpen(raw: unknown, phase: Phase | null | undefined): boolean {
  if (typeof raw !== 'string' || !raw.trim() || !phase) return true;
  return windowPhases(raw).includes(phase);
}

/** 窗口胶囊：`限 晨·昼` / `随时`；眼下不在窗口里就标灰。后端没给窗口时不画。 */
export function windowChip(raw: unknown, phase?: Phase | null): HTMLElement | null {
  if (typeof raw !== 'string' || !raw.trim()) return null;
  const text = raw.trim();
  const any = text === ANY_WINDOW;
  const open = windowOpen(text, phase);
  return h(
    'span.wchip',
    {
      class: any ? 'is-any' : open ? '' : 'is-closed',
      title: any ? '什么时段都能做' : open ? '现在正是时候' : `现在不是时候：只能在 ${text}`,
    },
    any ? ANY_WINDOW : `限 ${text}`,
  );
}

/** 不在窗口里时的本地提示（只给没有后端 reason 的兜底动作用）。 */
export function windowReason(label: string, raw: unknown): string {
  return typeof raw === 'string' && raw.trim() ? `现在不是时候：${label}只能在 ${raw.trim()}` : '';
}

// ---- 档位词 ----

/** 三档（低 / 中 / 高）。 */
export const BAND_ZH: Record<Band, string> = { 0: '低', 1: '中', 2: '高' };
export const BAND_LEVEL: Record<Band, 'bad' | 'warn' | 'ok'> = { 0: 'bad', 1: 'warn', 2: 'ok' };
/** 密码破译泄露风险的四档（低 / 中 / 高 / 极高）。 */
export const LEAK_BAND_ZH: Record<LeakBand, string> = { 0: '低', 1: '中', 2: '高', 3: '极高' };
export const LEAK_LEVEL: Record<LeakBand, 'ok' | 'warn' | 'bad'> = { 0: 'ok', 1: 'warn', 2: 'bad', 3: 'bad' };
/** 经费档（0..5）的说法：只说宽裕不宽裕，不说数字。 */
export const STEP_ZH = ['见底', '紧巴巴', '勉强够', '够用', '宽裕', '管够'];
export const STEPS_MAX = 5;

function toStep(raw: unknown, max: number): number | null {
  if (typeof raw !== 'number' || !Number.isFinite(raw)) return null;
  const n = Math.round(raw);
  return n >= 0 && n <= max ? n : null;
}

/** 旧后端的 0–1 数值 → 三档；thresholds = [中, 高]。 */
function bandFromUnit(v: unknown, thresholds: [number, number]): Band | null {
  if (typeof v !== 'number' || !Number.isFinite(v)) return null;
  return v >= thresholds[1] ? 2 : v >= thresholds[0] ? 1 : 0;
}

/** 评估的可信度档：后端 confidence_band 优先；否则按旧数值推；再没有取「中」。 */
export function assessmentBand(a: Assessment | null | undefined): Band {
  return (toStep(a?.confidence_band, 2) as Band | null) ?? bandFromUnit(a?.confidence, [0.5, 0.75]) ?? 1;
}

/** 来源的基础可靠度档。 */
export function sourceReliabilityBand(src: IntelSource | null | undefined): Band {
  return (toStep(src?.reliability_band, 2) as Band | null) ?? bandFromUnit(src?.reliability, [0.5, 0.75]) ?? 1;
}

/** 来源的信任档。 */
export function sourceTrustBand(src: IntelSource | null | undefined): Band {
  return (toStep(src?.trust_band, 2) as Band | null) ?? bandFromUnit(src?.trust, [0.35, 0.6]) ?? 1;
}

/** 来源的经费档（0..5）。 */
export function sourceFundingSteps(src: IntelSource | null | undefined): number {
  const given = toStep(src?.funding_steps, STEPS_MAX);
  if (given !== null) return given;
  if (typeof src?.funding === 'number' && Number.isFinite(src.funding)) {
    return Math.max(0, Math.min(STEPS_MAX, Math.round(src.funding * STEPS_MAX)));
  }
  return 2;
}

/** 旧后端的 0–1 泄露风险 → 四档。 */
export function leakBandFromUnit(v: number): LeakBand {
  return v >= 0.75 ? 3 : v >= 0.5 ? 2 : v >= 0.25 ? 1 : 0;
}

/** Ultra 泄露风险档：后端 ultra_leak_band 优先；否则按旧数值推；再没有取「中」。 */
export function leakBandOf(it: Intel | null | undefined): LeakBand {
  const given = toStep(it?.ultra_leak_band, 3);
  if (given !== null) return given as LeakBand;
  if (typeof it?.ultra_leak === 'number' && Number.isFinite(it.ultra_leak)) return leakBandFromUnit(it.ultra_leak);
  return 1;
}

/** 特别行动处经费档（0..5）。 */
export function soeStepsOf(it: Intel | null | undefined): number {
  const given = toStep(it?.soe_steps, STEPS_MAX);
  if (given !== null) return given;
  if (typeof it?.soe_funding === 'number' && Number.isFinite(it.soe_funding)) {
    return Math.max(0, Math.min(STEPS_MAX, Math.round(it.soe_funding * STEPS_MAX)));
  }
  return 2;
}

/** 自大（0–1）→ 广播说错话的风险档。 */
export function gaffeBandFromHubris(hubris: number): Band {
  const risk = 0.15 + 0.35 * Math.max(0, hubris - 0.45);
  return risk >= 0.3 ? 2 : risk >= 0.2 ? 1 : 0;
}

/** 竞选广播说错话的风险档：后端 gaffe_band 优先；否则按自大推；再没有取「中」。 */
export function gaffeBandOf(c: Campaign | null | undefined): Band {
  const given = toStep(c?.gaffe_band, 2);
  if (given !== null) return given as Band;
  if (typeof c?.hubris === 'number' && Number.isFinite(c.hubris)) return gaffeBandFromHubris(c.hubris);
  return 1;
}

/** 档位量条：按档位画，不按精确数值画。 */
export function bandMeter(band: number, max: number, level: string): HTMLElement {
  const width = Math.round(((Math.max(0, Math.min(max, band)) + 1) / (max + 1)) * 100);
  return h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${width}%` }));
}

/** 经费档量条：一格一档，不写数字。 */
export function stepMeter(steps: number, level = 'brass'): HTMLElement {
  const n = Math.max(0, Math.min(STEPS_MAX, Math.round(steps)));
  return h(
    'span.steps',
    { class: `steps--${level}`, role: 'img', 'aria-label': STEP_ZH[n] ?? '' },
    Array.from({ length: STEPS_MAX }, (_, i) => h('i', { class: i < n ? 'is-on' : '' })),
  );
}

/** 档位胶囊：`可信度 高` 这样的一行字。 */
export function bandChip(label: string, text: string, tone: 'ok' | 'warn' | 'bad' | 'mute' = 'mute'): HTMLElement {
  return h('span.bandchip', { dataset: { tone } }, label ? h('span.bandchip__k', null, label) : null, h('b.bandchip__v', null, text));
}

// ---- 课题把握 ----

export const RESEARCH_BANDS: ResearchBand[] = ['十拿九稳', '多半能成', '五五开', '没把握'];
/** 缺字段时的中间档。 */
export const RESEARCH_BAND_NEUTRAL: ResearchBand = '五五开';

/** 课题的把握档（后端没给或给了不认识的词时取中间档）。 */
export function researchBandOf(raw: unknown): ResearchBand {
  return RESEARCH_BANDS.includes(raw as ResearchBand) ? (raw as ResearchBand) : RESEARCH_BAND_NEUTRAL;
}

export function researchBandTone(band: string): 'ok' | 'warn' | 'bad' {
  if (band === '十拿九稳' || band === '多半能成') return 'ok';
  if (band === '没把握') return 'bad';
  return 'warn';
}

// ---- 邀约 ----

export const INVITE_ODDS: InviteOdds[] = ['十拿九稳', '多半会来', '没把握', '多半碰壁'];

/** 邀约被接受的把握（后端没给时取中间档「没把握」）。 */
export function inviteOddsOf(raw: unknown): InviteOdds {
  return INVITE_ODDS.includes(raw as InviteOdds) ? (raw as InviteOdds) : '没把握';
}

export function inviteOddsTone(odds: string): 'ok' | 'warn' | 'bad' {
  if (odds === '十拿九稳' || odds === '多半会来') return 'ok';
  if (odds === '多半碰壁') return 'bad';
  return 'warn';
}

// ---- 谍战风险说明 ----

/**
 * 谍战行动的风险说明：新后端给的是不带数字的档位词；旧后端给「增加 6 个百分点」这类精确数字，
 * 这里一律换成档位词，界面上不出现精确概率。
 */
export function deskRiskOf(g: DeskAction | null | undefined): string | undefined {
  const raw = typeof g?.risk === 'string' ? g.risk.trim() : '';
  if (!raw) return undefined;
  if (!/\d/.test(raw)) return raw;
  const m = /(\d+(?:\.\d+)?)\s*(?:%|％|个百分点|个点)/.exec(raw);
  const n = m ? Number(m[1]) : 0;
  const down = /降低|下降|减少|压低|[-−]/.test(raw);
  const word = n >= 9 ? '明显' : '小幅';
  const tail = /前线[^，,。；;]*/.exec(raw);
  return `暴露风险：${word}${down ? '下降' : '上升'}${tail ? `（${tail[0]}）` : ''}`;
}

/** 风险说明的语义色：下降是好事，明显上升是坏事。 */
export function riskToneOf(risk: string | undefined): 'good' | 'warn' | 'bad' {
  if (!risk) return 'warn';
  if (/下降|降低|减少/.test(risk)) return 'good';
  if (/明显|大幅|极高|高/.test(risk)) return 'bad';
  return 'warn';
}

// ---- 情报面板：时段窗口与可用性 ----

export interface Gate { available: boolean; reason: string; window: string | null }

/** 情报面板上的一种操作现在能不能做（后端没给 available 时一律当能做）。 */
export function intelGateOf(it: Intel | null | undefined, key: IntelActionKey): Gate {
  const available = it?.available?.[key] !== false;
  const reason = typeof it?.reasons?.[key] === 'string' ? it.reasons![key]!.trim() : '';
  const window = typeof it?.windows?.[key] === 'string' && it.windows![key]!.trim() ? it.windows![key]!.trim() : null;
  return { available, reason, window };
}

/** 竞选的一种动作现在能不能做（后端没给 available 时一律当能做）。 */
export function campaignGateOf(c: Campaign | null | undefined, kind: CampaignKind): Gate {
  const available = c?.available?.[kind] !== false;
  const reason = typeof c?.reasons?.[kind] === 'string' ? c.reasons![kind]!.trim() : '';
  const window = typeof c?.windows?.[kind] === 'string' && c.windows![kind]!.trim() ? c.windows![kind]!.trim() : null;
  return { available, reason, window };
}

/** 外交行动现在能不能发起：后端 available 优先；没给就按锁定与冷却推。 */
export function diploGateOf(a: { locked?: boolean; cooldown?: number; available?: boolean; reason?: string; window?: string } | null | undefined): Gate {
  const available = typeof a?.available === 'boolean' ? a.available : !(a?.locked === true) && !(Number(a?.cooldown ?? 0) > 0);
  const reason = typeof a?.reason === 'string' ? a.reason.trim() : '';
  const window = typeof a?.window === 'string' && a.window.trim() ? a.window.trim() : null;
  return { available, reason, window };
}

/** 国策现在能不能开始：后端 available 优先；没给就看是不是「可选」态。 */
export function focusGateOf(f: { state?: number; available?: boolean; reason?: string; window?: string } | null | undefined): Gate {
  // 后端给了 available：原样信它；没给：可选态就是能开始
  const available = typeof f?.available === 'boolean' ? f.available : f?.state === 1;
  const reason = typeof f?.reason === 'string' ? f.reason.trim() : '';
  const window = typeof f?.window === 'string' && f.window.trim() ? f.window.trim() : null;
  return { available, reason, window };
}

// ---- 情报 / 科研的清单 ----

/** 正在左右战局的情报（字段齐全的才留）。 */
export function intelMarksOf(it: Intel | null | undefined): IntelMark[] | null {
  const raw = it?.marks;
  if (!Array.isArray(raw)) return null;
  const out: IntelMark[] = [];
  for (const m of raw) {
    if (!m || typeof m !== 'object') continue;
    const note = str(m.note, '');
    const theater = str(m.theater_name, str(m.theater_id, ''));
    if (!note && !theater) continue;
    out.push({ theater_id: str(m.theater_id, ''), theater_name: theater, note, days_left: Math.max(0, Math.round(num(m.days_left, 0))), good: m.good !== false });
  }
  return out;
}

/** 仍在生效的谍战行动（字段齐全的才留）。 */
export function intelOpsOf(it: Intel | null | undefined): IntelOp[] | null {
  const raw = it?.ops;
  if (!Array.isArray(raw)) return null;
  const out: IntelOp[] = [];
  for (const o of raw) {
    if (!o || typeof o !== 'object') continue;
    const label = str(o.label, str(o.id, ''));
    if (!label) continue;
    out.push({ id: str(o.id, ''), label, note: str(o.note, ''), days_left: Math.max(0, Math.round(num(o.days_left, 0))) });
  }
  return out;
}

/** 失败过的课题清单（后端没给时返回空表）。 */
export function researchFailedOf(r: Research | null | undefined): ResearchFailed[] {
  const raw = r?.failed;
  if (!Array.isArray(raw)) return [];
  const out: ResearchFailed[] = [];
  for (const f of raw) {
    if (!f || typeof f !== 'object') continue;
    const name = str(f.name, str(f.id, ''));
    if (!name) continue;
    out.push({ id: str(f.id, ''), name, failed: Math.max(1, Math.round(num(f.failed, 1))), note: str(f.note, '') });
  }
  return out;
}

/** 进行中的课题里非负整数的计数（没给就是 0）。 */
export function countOf(raw: unknown): number {
  return typeof raw === 'number' && Number.isFinite(raw) ? Math.max(0, Math.round(raw)) : 0;
}

/** 还要等几天（0 = 现在就能再提）。 */
export function retryInOf(t: ResearchAvail | null | undefined): number {
  return countOf(t?.retry_in);
}

/** 进行中课题的一句话说明（后端没给就不写）。 */
export function researchNoteOf(a: ResearchActive | null | undefined): string {
  return str(a?.note, '');
}

/**
 * 把档位与清单字段补齐写回状态：旧后端只有精确数值时在这里折成档位，
 * 新后端给的档位原样保留。界面上只读档位。
 */
export function normalizeBandsState(s: State): State {
  const it = s.intel;
  if (it) {
    it.sources = Array.isArray(it.sources) ? it.sources : [];
    it.assessments = Array.isArray(it.assessments) ? it.assessments : [];
    for (const src of it.sources) {
      if (!src || typeof src !== 'object') continue;
      src.reliability_band = sourceReliabilityBand(src);
      src.trust_band = sourceTrustBand(src);
      src.funding_steps = sourceFundingSteps(src);
    }
    for (const a of it.assessments) if (a && typeof a === 'object') a.confidence_band = assessmentBand(a);
    it.ultra_leak_band = leakBandOf(it);
    it.soe_steps = soeStepsOf(it);
    it.hubris_warn = it.hubris_warn === true;
    it.marks = intelMarksOf(it) ?? [];
    it.ops = intelOpsOf(it) ?? [];
    it.windows ??= {};
    it.available ??= {};
    it.reasons ??= {};
  }
  const c = s.campaign;
  if (c) {
    c.gaffe_band = gaffeBandOf(c);
    c.windows ??= {};
    c.available ??= {};
    c.reasons ??= {};
  }
  const r = s.war?.research;
  if (r) r.failed = researchFailedOf(r);
  return s;
}
