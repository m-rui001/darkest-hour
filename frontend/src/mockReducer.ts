// mock 模式下的最小 reducer：让界面在后端未就绪时也能真实地"玩"起来。
// 只实现外壳与场景层需要的命令；其余命令返回 ok 但不改变状态（并在控制台提示）。
import type {
  ActiveBattle, Band, BattleIntervention, BoxImpact, BoxItem, BoxOption, Bulletin, CampaignKind, Command, Crisis, DecideStyle,
  DeskAction, InspectTarget, IntelActionKey, LeakBand, PersonAction, Phase, Posture,
  PhaseSummaryItem, Proposal, ProposalPreview, RedeployAsset, SaveSlot, SlipTargetKind, SpeechTone,
  SpyOp, State, TerritoryChange, TreatmentId,
} from './types';
import { addDays, nextPhase, parseDate } from './util/format';
import { mockScene } from './mock';
import { ACTION_COOLDOWN, PET_REPLY, actionsOf, defaultActionsOf, deriveInviteOdds, inviteOddsOf, isInvite } from './util/interactions';
import {
  ASSETS, ASSET_ZH, DEAL_DAYS, DEAL_MAX_ACTIVE, LEAK_BAND_ZH, REDEPLOY_MAX, RESEARCH_BANDS, SLIP_COST_CAPITAL, SLIP_MAX,
  allowsActionSlip, bulletinOf,
  allowedPosturesOf, battleOf, cabinetOf, crisesOf, defaultDesk, deploymentOf, deskOf, directiveOf, fallbackPlayEffects, feelOf,
  gaffeBandFromHubris, gambitGateOpen, gambitGateReason, gambitsOf, isElevated, normalizePostureId,
  normalizeV4State,
  optionDisabledOf, optionMoodOf,
  optionToneOf, redeployRisk, researchBandOf, researchFailedOf, theaterOfRegionId, windowOpen, windowReason,
} from './util/v2';
import { fallbackTreatments, TREATMENT_STATIC, treatmentReason } from './util/treatments';

export type { SaveSlot } from './types';

/** 14 个存档槽：自动 + 快速 + 12 手动（契约 2.5） */
export const SLOTS: string[] = ['auto', 'quick', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10', '11', '12'];

/** 四时段的钟点与当日进度（契约 2.3） */
export const PHASE_CLOCK: Record<Phase, { hour: number; label: string; range: string; progress: number; time: string }> = {
  morning: { hour: 8, label: '晨', range: '08:00 - 12:00', progress: 0.25, time: '08:00' },
  day: { hour: 13, label: '昼', range: '12:00 - 18:00', progress: 0.5, time: '13:00' },
  evening: { hour: 19, label: '暮', range: '18:00 - 23:00', progress: 0.75, time: '19:00' },
  night: { hour: 23.5, label: '夜', range: '23:00 - 次日 08:00', progress: 1, time: '23:30' },
};

const SAVE_PREFIX = 'tbd.mock.save.';
const META_PREFIX = 'tbd.mock.savemeta.';

const WORK_ACTS = new Set(['work', 'box', 'cos', 'cabinet', 'night_work']);

const DIARY_LINES = [
  '荷兰投降的谣言在外交部流传。海军部照常运转。',
  '哈利法克斯在午餐时提到"试探一下墨索里尼"。首相没有接话。',
  '《泰晤士报》今晨的社论说，政府必须"把真相告诉人民"。',
  '首相凌晨两点还在口授备忘录。私人秘书在走廊里打盹。',
  '海军部送来本周护航报表：损失比上周少了两艘。',
  '国王陛下下午接见了首相。谈话内容没有记录。',
  '克莱门汀从查特韦尔打来电话。首相只说了三分钟。',
];

const TOASTS = [
  '陆军部：本土防空警报系统已就绪',
  '海军部：本周护航损失 0.02 百万吨',
  '新闻处：《泰晤士报》支持政府',
  '内阁办公室：战时内阁会议纪要已归档',
];

/** 一份呈文的选项：明牌赞成 / 反对 + 性格倾向（契约 1.1 / 1.6）。 */
interface SubOption {
  id: string;
  label: string;
  hint: string;
  /** 赞成阵营（绿标） */
  pros: string[];
  /** 反对阵营（红标） */
  cons: string[];
  /** 性格倾向：强硬拍板 / 陪笑妥协 / 温情 / 繁文缛节 */
  tone: 'bold' | 'polite' | 'warm' | 'bureaucratic';
  /** 效果胶囊（契约 24 §3.1）：这一手的真实收益与代价，明牌给玩家看。 */
  impact: BoxImpact[];
  /** 后端判定现在不能批（契约 24 §2.2 的 60 天重申封堵）。 */
  disabled?: boolean;
  disabled_reason?: string;
}

interface Submission {
  title: string;
  from: string;
  kind: 'memo' | 'report' | 'cable' | 'letter' | 'press' | 'bulletin';
  body: string;
  options: SubOption[];
  urgent: boolean;
  /** 能不能贴「本日办结」红签：家书 / 医嘱 / 私人来信一律不行（契约 1.1） */
  allowSlip: boolean;
}

/**
 * 各时段会递上来的呈文（模拟后端 deliver_submissions 按 phase 分流）。
 * V4 起没有「压下 / 再等等」这类水选项：每个选项都有硬道理，并明牌谁赞成、谁反对。
 */
const SUBMISSIONS: Record<Phase, Submission[]> = {
  morning: [
    {
      title: '步兵装备追加拨款', from: '军需部', kind: 'memo', urgent: false, allowSlip: true,
      body: '军需大臣请求再拨 40 万镑用于步枪与轻机枪。工厂已经在加班，缺的是钱和熟练工。',
      options: [
        { id: 'approve', label: '照拨', hint: '步兵装备库存会涨，资本 -3', pros: ['军方', '军需部'], cons: ['财政部', '伍德'], tone: 'bold' , impact: [{ text: '步兵装备库存 +2200', dir: 'up' }, { text: '政治资本 −3', dir: 'down' }, { text: '战争支持 +1', dir: 'up' }] },
        { id: 'half', label: '只拨一半', hint: '库存涨得慢，资本 -1', pros: ['财政部'], cons: ['军方', '军需部'], tone: 'bureaucratic' , impact: [{ text: '步兵装备库存 +1100', dir: 'up' }, { text: '政治资本 −1', dir: 'down' }] },
        { id: 'refuse', label: '驳回', hint: '军需大臣会记一笔', pros: ['财政部', '伍德'], cons: ['军方', '军需部'], tone: 'bold' , impact: [{ text: '内阁团结 −0.5', dir: 'down' }, { text: '军需大臣怨气 +6', dir: 'down' }] },
      ],
    },
    {
      title: '影子工厂二期立项', from: '生产委员会', kind: 'report', urgent: false, allowSlip: true,
      body: '比弗布鲁克建议把三座汽车厂改成飞机制造厂，需要 60 万镑与两周工期。',
      options: [
        { id: 'approve', label: '三座全改', hint: '战斗机产量提升，资本 -4', pros: ['比弗布鲁克', '空军部'], cons: ['财政部'], tone: 'bold' , impact: [{ text: '战斗机产量 +40', dir: 'up' }, { text: '产线效率 +5%', dir: 'up' }, { text: '政治资本 −4', dir: 'down' }] },
        { id: 'two', label: '先改两座', hint: '产量涨一半，资本 -2', pros: ['财政部'], cons: ['比弗布鲁克'], tone: 'bureaucratic' , impact: [{ text: '战斗机产量 +18', dir: 'up' }, { text: '政治资本 −2', dir: 'down' }] },
        { id: 'refuse', label: '驳回', hint: '比弗布鲁克会拍桌子', pros: ['财政部'], cons: ['比弗布鲁克', '空军部'], tone: 'bold' , impact: [{ text: '战斗机产量不变', dir: 'neutral' }, { text: '比弗布鲁克怨气 +6', dir: 'down' }] },
      ],
    },
  ],
  day: [
    {
      title: '法国战区请战', from: '戈特勋爵', kind: 'cable', urgent: true, allowSlip: true,
      body: '戈特来电：阿拉斯一线德军装甲师孤军深入，请求立刻发动局部反击。',
      options: [
        { id: 'allow', label: '准许反击', hint: '战区转局部反击，准备度会掉', pros: ['戈特', '军方'], cons: ['布鲁克', '总参谋部'], tone: 'bold' , impact: [{ text: '敦刻尔克进度 +6', dir: 'up' }, { text: '准备度 −6%', dir: 'down' }, { text: '战区转局部反击', dir: 'neutral' }] },
        { id: 'hold', label: '令其坚守', hint: '保持防御整备，准备度回升', pros: ['布鲁克', '总参谋部'], cons: ['戈特'], tone: 'bureaucratic' , impact: [{ text: '敦刻尔克进度 +2', dir: 'up' }, { text: '准备度 +3%', dir: 'up' }] },
      ],
    },
    {
      title: '美国贷款试探', from: '外交部', kind: 'memo', urgent: false, allowSlip: true,
      body: '罗斯福的特使私下问起驱逐舰换基地的可能。华盛顿还在观望。',
      options: [
        { id: 'push', label: '正式去函', hint: '美国态度 +, 资本 -2', pros: ['外交部', '罗斯福'], cons: ['哈利法克斯', '主和派'], tone: 'bold' , impact: [{ text: '美国态度 +5', dir: 'up' }, { text: '政治资本 −2', dir: 'down' }] },
        { id: 'quiet', label: '先让特使带口信', hint: '不花资本，态度涨得慢', pros: ['哈利法克斯'], cons: ['外交部'], tone: 'polite' , impact: [{ text: '美国态度 +2', dir: 'up' }, { text: '不花资本', dir: 'neutral' }] },
        { id: 'refuse', label: '回绝', hint: '华盛顿会记一笔', pros: ['主和派'], cons: ['外交部', '罗斯福'], tone: 'bold' , impact: [{ text: '美国态度 −3', dir: 'down' }, { text: '主和派底气 +', dir: 'up' }] },
      ],
    },
    {
      title: '法国战区候命训令', from: '总参谋部', kind: 'cable', urgent: true, allowSlip: true,
      body: '法国战区请求新训令：德军装甲集群正往海峡压，前线等一句话。',
      options: [
        { id: 'reinforce', label: '急调防空与弹药顶住前线', hint: '把本土库存的炮弹和一队战机先塞过去，稳住战线，但财政部和本土防空司令都会骂娘。', pros: ['戈特', '前线司令'], cons: ['财政部', '本土防空'], tone: 'bold', impact: [{ text: '战区控制 +4%', dir: 'up' }, { text: '战斗机 −30', dir: 'down' }, { text: '政治资本 −2', dir: 'down' }] },
        { id: 'holdline', label: '设定要点固守线', hint: '沿阿拉斯—海峡一线掘壕死守，伤亡会涨，但装甲冲不动。', pros: ['布鲁克', '总参谋部'], cons: ['戈特'], tone: 'bureaucratic', impact: [{ text: '控制流失减半', dir: 'up' }, { text: '每日伤亡 +12%', dir: 'down' }, { text: '准备度 −2%', dir: 'down' }] },
        { id: 'reaffirm', label: '维持现有训令', hint: '什么都不改，让前线照旧执行。', pros: ['财政部'], cons: ['戈特', '总参谋部'], tone: 'polite', impact: [{ text: '不耗资源', dir: 'neutral' }], disabled: true, disabled_reason: '60 天内已重申过训令，前线需要新指令或增援' },
      ],
    },
  ],
  evening: [
    {
      title: '德国空袭目标评估', from: '空军部', kind: 'report', urgent: true, allowSlip: true,
      body: '道丁判断：德军今晚会盯着机场打。战斗机部队需要留作预备队。',
      options: [
        { id: 'reserve', label: '留预备队', hint: '损失小，但机场可能受损', pros: ['道丁', '空军部'], cons: ['陆军部'], tone: 'bureaucratic' , impact: [{ text: '战机损失减少', dir: 'up' }, { text: '机场设施受损', dir: 'down' }] },
        { id: 'commit', label: '全力迎战', hint: '战果大，损失也大', pros: ['陆军部', '军方'], cons: ['道丁'], tone: 'bold' , impact: [{ text: '击落敌机更多', dir: 'up' }, { text: '战机损失翻倍', dir: 'down' }] },
      ],
    },
    {
      title: '码头工人罢工苗头', from: '劳工部', kind: 'press', urgent: false, allowSlip: true,
      body: '利物浦码头工人因为配给问题在酝酿停工。贝文建议先发加班费。',
      options: [
        { id: 'pay', label: '发加班费', hint: '资本 -3，舆情 +', pros: ['贝文', '工党'], cons: ['财政部', '伍德'], tone: 'warm' , impact: [{ text: '舆情 +', dir: 'up' }, { text: '政治资本 −3', dir: 'down' }] },
        { id: 'talk', label: '先去谈', hint: '花 1 小时，罢工不会立刻扩大', pros: ['财政部'], cons: ['贝文', '工党'], tone: 'polite' , impact: [{ text: '罢工暂缓', dir: 'up' }, { text: '耗时 1 小时', dir: 'neutral' }] },
        { id: 'hard', label: '强硬弹压', hint: '码头立刻复工，舆情与工党都记仇', pros: ['保守党后排'], cons: ['贝文', '工党', '码头工人'], tone: 'bold' , impact: [{ text: '码头立刻复工', dir: 'up' }, { text: '工党支持 −', dir: 'down' }, { text: '舆情 −', dir: 'down' }] },
      ],
    },
  ],
  night: [
    {
      title: '克莱门汀的短笺', from: '查特韦尔', kind: 'letter', urgent: false, allowSlip: false,
      body: '她问你昨晚睡了几个钟头，说园子里的玫瑰开了一茬。',
      options: [
        { id: 'reply', label: '回信', hint: '家庭和睦 +，花 1 小时', pros: ['克莱门汀', '家人'], cons: [], tone: 'warm' , impact: [{ text: '家庭和睦 +', dir: 'up' }, { text: '耗时 1 小时', dir: 'neutral' }] },
        { id: 'call', label: '打电话', hint: '花 1 小时，怨气降得快', pros: ['克莱门汀'], cons: [], tone: 'warm' , impact: [{ text: '家人怨气下降', dir: 'up' }, { text: '耗时 1 小时', dir: 'neutral' }] },
        { id: 'send', label: '让人送一束玫瑰', hint: '不花时间，资本 -1', pros: ['玛丽', '家人'], cons: ['柯尔维尔'], tone: 'warm' , impact: [{ text: '家庭和睦 +', dir: 'up' }, { text: '政治资本 −1', dir: 'down' }] },
      ],
    },
    {
      title: '莫兰医生的睡眠提醒', from: '莫兰勋爵', kind: 'memo', urgent: false, allowSlip: false,
      body: '医生看了你这周的作息：连续三晚两点以后才睡。他建议今晚服一剂镇静。',
      options: [
        { id: 'obey', label: '听医生的', hint: '睡眠债下降，认知略降', pros: ['莫兰医生'], cons: ['柯尔维尔'], tone: 'polite' , impact: [{ text: '睡眠债下降', dir: 'up' }, { text: '认知略降', dir: 'down' }] },
        { id: 'ignore', label: '还有事要办', hint: '睡眠债继续涨', pros: ['柯尔维尔'], cons: ['莫兰医生'], tone: 'bold' , impact: [{ text: '睡眠债继续涨', dir: 'down' }, { text: '不耗时间', dir: 'neutral' }] },
      ],
    },
  ],
};

function clamp(v: number, lo: number, hi: number): number {
  return Math.max(lo, Math.min(hi, v));
}

function drift(v: number, amount: number, lo = 0, hi = 100): number {
  return Math.round(clamp(v + (Math.random() * 2 - 1) * amount, lo, hi) * 10) / 10;
}

function pushDiary(s: State, text: string): void {
  if (!text) return;
  s.diary.unshift({ date: s.time.date, text });
  if (s.diary.length > 30) s.diary.length = 30;
}

function blockLen(b: { start: number; end: number }): number {
  const d = (b.end - b.start + 24) % 24;
  return d <= 0 ? 1 : d;
}

/** 作息 → 这段能办公几小时、规律度多少。 */
export function scheduleStats(s: State): { work: number; sleep: number; night: number; regularity: number; perPhase: number } {
  const blocks = s.schedule.blocks;
  const work = blocks.filter((b) => WORK_ACTS.has(b.activity)).reduce((n, b) => n + blockLen(b), 0);
  const explicitSleep = blocks.filter((b) => b.activity === 'sleep' || b.activity === 'nap').reduce((n, b) => n + blockLen(b), 0);
  const covered = Math.min(24, blocks.reduce((n, b) => n + blockLen(b), 0));
  const implicitSleep = Math.max(0, 24 - covered);
  const sleep = Math.min(24, explicitSleep + implicitSleep);
  const night = blocks.filter((b) => b.activity === 'night_work').reduce((n, b) => n + blockLen(b), 0);
  const need = Math.max(4, s.schedule.sleep_need || 7.5);
  const regularity = Math.round(clamp(0.42 + Math.min(1, sleep / need) * 0.42 - night * 0.05 - Math.max(0, work - 10) * 0.02, 0.05, 0.98) * 100) / 100;
  const perPhase = Math.max(1, Math.round(work / 4));
  return { work, sleep, night, regularity, perPhase };
}

function applySchedule(s: State): void {
  const st = scheduleStats(s);
  s.schedule.regularity = st.regularity;
  s.hours_phase_total = st.perPhase;
  s.hours_left = st.perPhase;
  s.hours_used_today = 0;
}

function spendHours(s: State, hours: number): boolean {
  const left = s.hours_left ?? 0;
  if (hours > left) return false;
  s.hours_left = Math.round((left - hours) * 10) / 10;
  s.hours_used_today = Math.round(((s.hours_used_today ?? 0) + hours) * 10) / 10;
  return true;
}

/** 危机到期后的下一张牌：mock 只做阶段轮换，保证始终有 2~3 个倒计时可玩。 */
const NEXT_CRISIS: Record<string, Omit<Crisis, 'progress' | 'target' | 'days_left' | 'trend' | 'urgency'>> = {
  dunkirk_window: {
    id: 'britain_air_war', title: '不列颠空战警报', room_hint: 'map', tab_hint: '海空',
    summary: '海峡上空的飞机多得像蝗虫。机场、雷达和飞行员，我一个都不能再丢。',
    stakes: '制空失守：本土遭到登陆，国家意志与战争支持同时崩落',
  },
  cabinet_appeasers: {
    id: 'coalition_strain', title: '联合内阁裂痕', room_hint: 'map', tab_hint: '亲决',
    summary: '工党与保守党都在等我表态。把话说得太软会丢下院，说得太硬又会吓跑盟友。',
    stakes: '裂痕公开：阁员辞职，提案更难过关，政权资本大幅流失',
  },
  atlantic_lifeline: {
    id: 'wolfpack_summer', title: '狼群夏季攻势', room_hint: 'map', tab_hint: '海空',
    summary: '德国人把潜艇都放进了大西洋。船台上每少一艘商船，国内就少一船粮。',
    stakes: '护航崩溃：进口断流，工厂停工，战争在补给上输掉',
  },
};

function nextCrisis(c: Crisis, held: boolean, index: number): Crisis {
  const next = NEXT_CRISIS[c.id];
  return {
    ...(next ?? c),
    progress: held ? 34 : 12,
    target: 100,
    days_left: 14 + index * 4,
    trend: 0,
    urgency: held ? 'watch' : 'critical',
  };
}

/** 每天过一遍：冷却递减、危机结算、宠物互动次数清零。 */
// ---- V4：战报 / 生死簿 / 调防在途 / 交易承诺 的每日结算 ----
const ALLIED_OWNERS = new Set(['GBR', 'FRA', 'BEL', 'NLD', 'POL', 'GRE', 'NOR', 'DEN', 'YUG', 'SOV', 'USA', 'VIC', 'EGY', 'IRQ']);
const AXIS_OWNERS = new Set(['GER', 'ITA', 'JPN', 'HUN', 'ROM', 'BUL', 'FIN']);

function regionOf(s: State, id: string): { name: string; controller: string; owner: string } | null {
  const r = s.war.regions.find((x) => x.id === id);
  return r ? { name: r.name, controller: r.controller, owner: r.owner } : null;
}

/** 战线推到尽头就真的易手：让地图上的失守 / 光复是真的会发生的事。 */
function maybeFlipTerritory(s: State, front: { a: string; b: string; attacker: string; progress: number }): void {
  const b = regionOf(s, front.b);
  const a = regionOf(s, front.a);
  if (b && b.controller !== front.attacker && front.progress >= 0.72 && !front.b.startsWith('uk_')) {
    const target = s.war.regions.find((x) => x.id === front.b);
    if (target) target.controller = front.attacker;
  } else if (a && a.controller === front.attacker && front.progress <= 0.28 && !front.a.startsWith('uk_')) {
    const target = s.war.regions.find((x) => x.id === front.a);
    if (target) target.controller = AXIS_OWNERS.has(front.attacker) ? (ALLIED_OWNERS.has(target.owner) ? target.owner : 'GBR') : 'GER';
  }
}

/** 每天早上结算一份新的白厅战报（契约 1.2）。 */
function rollBulletin(s: State, prev: Bulletin | null): Bulletin {
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const before = (flags.prev_ctrl ?? {}) as Record<string, string>;
  const now: Record<string, string> = {};
  const changes: TerritoryChange[] = [];
  for (const r of s.war.regions) {
    now[r.id] = r.controller;
    const was = before[r.id];
    if (!was || was === r.controller) continue;
    const fell = AXIS_OWNERS.has(r.controller) && !AXIS_OWNERS.has(was);
    const reclaimed = ALLIED_OWNERS.has(r.controller) && !ALLIED_OWNERS.has(was);
    if (!fell && !reclaimed) continue;
    changes.push({
      day: s.time.day,
      date: s.time.date,
      region_id: r.id,
      region_name: r.name,
      from_owner: was,
      to_owner: r.controller,
      fell,
      summary: fell ? `${r.name}失守，落入${r.controller === 'ITA' ? '意军' : '德军'}之手` : `${r.name}光复，回到我方手中`,
    });
  }
  flags.prev_ctrl = now;
  s.flags = flags;

  const battles: ActiveBattle[] = [];
  const seen = new Set<string>();
  for (const f of s.war.fronts) {
    if (!f.active) continue;
    for (const id of [f.a, f.b]) {
      if (seen.has(id)) continue;
      seen.add(id);
      const region = regionOf(s, id);
      if (!region) continue;
      const theaterId = theaterOfRegionId(id);
      const theater = s.war.theaters.find((t) => t.id === theaterId);
      const sides = battleSides(s, id);
      const seedB = hashOf(s.time.date, id);
      const alliedPower = Math.max(8, Math.round(sides.allied * 10));
      const axisPower = Math.max(8, Math.round(sides.axis * 10));
      battles.push({
        id: `battle_${id}`,
        region_id: id,
        region_name: region.name,
        theater_id: theaterId ?? undefined,
        theater_name: theater?.name,
        kind: 'land',
        intensity: Math.max(0.25, Math.min(1, Math.abs(f.progress - 0.5) * 1.5 + 0.4)),
        status_zh: f.progress >= 0.56 ? '我军推进 · 阵地易手' : f.progress <= 0.42 ? '敌军压上 · 防线告急' : '僵持 · 反复拉锯',
        attacker_name: sides.attacker,
        defender_name: sides.defender,
        allied_power: alliedPower,
        axis_power: axisPower,
        progress: Math.round(Math.max(0, Math.min(1, f.progress)) * 100),
        allied_loss_today: `阵亡 ${120 + (seedB % 380)} 人`,
        axis_loss_today: `歼敌 ${90 + (seedB % 300)} 人`,
        modifiers: battleModifiers(s, theaterId),
        note: `${regionOf(s, f.a)?.name ?? f.a}—${regionOf(s, f.b)?.name ?? f.b}一线正在交火`,
        interventions: interventionsFor(s, theaterId),
      });
    }
  }

  const seed = hashOf(s.time.date, String(s.time.day));
  const casualties = 120 + (seed % 680);
  const civilian = 6 + ((seed >> 4) % 55);
  const enemy = Math.round(casualties * (0.55 + ((seed >> 6) % 50) / 100));
  const sunk = Math.round(((seed >> 8) % 26) * 10) / 10;
  const atlantic = s.war.theaters.find((t) => t.id === 'atlantic');
  if (atlantic && !battles.some((x) => x.kind === 'sea')) {
    const dep = deploymentOf(s).theaters.find((t) => t.id === 'atlantic');
    const escorts = dep?.escorts ?? 0;
    const need = 12;
    const axisPower = clamp(42 + (seed % 24), 42, 70);
    const alliedPower = clamp(28 + escorts * 2, 20, 80);
    battles.push({
      id: 'battle_sea_western_approaches',
      region_id: 'sea_western_approaches',
      region_name: '西部航道',
      theater_id: 'atlantic',
      theater_name: atlantic.name,
      kind: 'sea',
      intensity: 0.72,
      status_zh: escorts < need ? '狼群绞杀 · 吨位告急' : '狼群试探 · 护航顶住',
      attacker_name: '德军大西洋 U 艇狼群',
      defender_name: '皇家海军西部航道护航队',
      allied_power: alliedPower,
      axis_power: axisPower,
      progress: Math.round((alliedPower / (alliedPower + axisPower)) * 100),
      allied_loss_today: `沉船 ${Math.round(sunk)} 千吨`,
      axis_loss_today: `击沉潜艇 ${(seed >> 3) % 3} 艘`,
      modifiers: escorts < need ? [`护航不足 −${Math.min(20, (need - escorts) * 2)}%`, '空中巡逻缺口 −10%'] : ['护航充足 +6%'],
      note: '商船队在爱尔兰以西连遭夜袭，护航舰捉襟见肘。',
      interventions: interventionsFor(s, 'atlantic'),
    });
  }
  const fell = changes.find((c) => c.fell);
  const note = fell
    ? `${fell.region_name}失守；${battles.length} 处战线正在激战。`
    : battles.length ? `${battles.length} 处战线正在激战，昨日无重大失守。` : '昨日前线相对平静。';
  return {
    date: s.time.date,
    casualties_today: casualties,
    casualties_total: Math.round((prev?.casualties_total ?? 14000) + casualties),
    civilian_today: civilian,
    civilian_total: Math.round((prev?.civilian_total ?? 380) + civilian),
    enemy_losses_today: enemy,
    sunk_today_kt: sunk,
    active_battles: battles,
    territory_changes: changes,
    headline_note: `昨日英军与盟军伤亡约 ${casualties} 人，平民 ${civilian} 人。${note}`,
  };
}

/** 首要生死簿：跟着最危急的危机走，但保留后端 / mock 给的直达步骤。 */
function refreshDirective(s: State): void {
  const top = crisesOf(s)[0];
  const cur = s.directive;
  if (!top) return;
  if (!cur || !cur.title.includes(top.title)) {
    s.directive = directiveOf({ ...s, directive: undefined }) ?? undefined;
    return;
  }
  cur.urgency = top.urgency;
  cur.days_left = top.days_left;
  cur.progress = top.progress;
  cur.target = top.target;
  if (!cur.why) cur.why = top.summary;
}

/** 每天早上 08:00：红签重置、在途转场落地、承诺倒计时与违约、战报与生死簿刷新。 */
function newDayV4(s: State, summary: PhaseSummaryItem[]): void {
  s.action_slips_max = Math.max(1, Math.round(s.action_slips_max ?? SLIP_MAX));
  s.action_slips_left = s.action_slips_max;

  // 调防在途：转场天数走完就落到目标战区
  const dep = deploymentOf(s);
  const flying = [];
  for (const t of dep.in_transit) {
    const left = t.days_left - 1;
    if (left > 0) { flying.push({ ...t, days_left: left }); continue; }
    const to = dep.theaters.find((x) => x.id === t.to);
    if (!to) continue;
    to[t.asset] += t.amount;
    const line = `${t.amount} 支${t.asset_zh}转场到位，${to.name}战区实力回升。`;
    s.toasts.push(line);
    summary.push({ kind: 'war', text: line });
  }
  dep.in_transit = flying;
  s.war.deployment = dep;

  // 私下交易：14 天到期没兑现就当场翻脸（契约 1.4）
  const cab = cabinetOf(s);
  const open = [];
  for (const d of cab.deals_active) {
    if (d.fulfilled) continue;
    const left = d.days_left - 1;
    if (left > 0) { open.push({ ...d, days_left: left }); continue; }
    const p = s.people.find((x) => x.id === d.person);
    if (p) {
      p.trust = bump(p.trust, -15);
      p.resentment = bump(p.resentment, 18);
      p.recent_note = `承诺落空：${d.promise_zh}。`;
    }
    s.politics.cabinet_unity = bump(s.politics.cabinet_unity, -5);
    s.toasts.push(`${d.person_name}翻脸了：「${d.promise_zh}」到期没兑现。`);
    pushDiary(s, `${d.person_name}因为我没能兑现「${d.promise_zh}」而翻了脸。`);
    summary.push({ kind: 'politics', text: `对${d.person_name}的承诺违约：信任 −15、怨气 +18、内阁团结 −5。` });
  }
  cab.deals_active = open;
  s.cabinet = cab;

  // 奇谋冷却
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const cd = (flags.gambit_cd ?? {}) as Record<string, number>;
  for (const k of Object.keys(cd)) {
    cd[k] = Math.max(0, (cd[k] ?? 0) - 1);
    if (cd[k] <= 0) delete cd[k];
  }
  flags.gambit_cd = cd;
  // 交易带来的 10 天提案阻力减免
  if (typeof flags.deal_resist_days === 'number') {
    flags.deal_resist_days = Math.max(0, flags.deal_resist_days - 1);
  }
  s.flags = flags;

  // 战报与生死簿
  s.bulletin = rollBulletin(s, bulletinOf(s));
  refreshDirective(s);
  const b = s.bulletin;
  summary.push({ kind: 'war', text: `白厅战报：昨日伤亡 ${b.casualties_today} 人，平民 ${b.civilian_today} 人。${b.headline_note}` });
}

function newDay(s: State): PhaseSummaryItem[] {
  const summary: PhaseSummaryItem[] = [];
  const cooldowns = s.mind.treatment_cooldowns ?? {};
  for (const id of Object.keys(cooldowns) as TreatmentId[]) {
    cooldowns[id] = Math.max(0, Math.round((cooldowns[id] ?? 0) - 1));
  }
  s.mind.treatment_cooldowns = cooldowns;
  s.mind.coping_used = false;
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const cd = (flags.person_cd ?? {}) as Record<string, number>;
  for (const k of Object.keys(cd)) {
    cd[k] = Math.max(0, (cd[k] ?? 0) - 1);
    if (cd[k] <= 0) delete cd[k];
  }
  flags.person_cd = cd;
  delete flags.pet_day;
  s.flags = flags;
  for (const p of s.people) {
    if (!p.actions) continue;
    p.actions = p.actions.map((a) => ({ ...a, cooldown_left: Math.max(0, (a.cooldown_left ?? 0) - 1) }));
  }

  // 课题：进度推进，到期按把握档掷一次；做砸的记进「失败过的课题」，过几天才能再提
  const research = s.war.research;
  const active: typeof research.active = [];
  for (const a of research.active) {
    const left = Math.max(0, a.days_left - 1);
    const total = Math.max(1, Math.round(a.days_left / Math.max(0.05, 1 - a.progress)));
    const progress = Math.min(1, Math.round((a.progress + 1 / total) * 1000) / 1000);
    if (left > 0) { active.push({ ...a, days_left: left, progress }); continue; }
    const band = researchBandOf(a.band);
    const pOk = band === '十拿九稳' ? 0.92 : band === '多半能成' ? 0.7 : band === '五五开' ? 0.5 : 0.25;
    const tries = (a.attempts ?? 1);
    if (Math.random() <= pOk) {
      research.completed.push(a.id);
      s.toasts.push(`课题「${a.name}」做成了。`);
      pushDiary(s, `「${a.name}」做成了。`);
      summary.push({ kind: 'war', text: `科研：「${a.name}」完成。` });
      continue;
    }
    const failed = [...researchFailedOf(research).filter((f) => f.id !== a.id)];
    failed.push({ id: a.id, name: a.name, failed: tries, note: '试验没过关，样机报废。' });
    research.failed = failed;
    const queued = research.available.find((t) => t.id === a.id);
    if (queued) {
      queued.failed = tries;
      queued.retry_in = 10;
      queued.failure_note = '试验没过关，样机报废。';
      queued.band = '没把握';
    }
    s.toasts.push(`课题「${a.name}」失败了：试验没过关。`);
    pushDiary(s, `「${a.name}」失败了。试验没过关，样机报废。`);
    summary.push({ kind: 'war', text: `科研：「${a.name}」失败，过些日子才能再提。` });
  }
  research.active = active;
  for (const t of research.available) {
    if ((t.retry_in ?? 0) > 0) t.retry_in = Math.max(0, (t.retry_in ?? 0) - 1);
  }

  // 情报影响与谍战行动：倒计时走完就收尾
  if (s.intel) {
    s.intel.marks = (s.intel.marks ?? []).map((m) => ({ ...m, days_left: m.days_left - 1 })).filter((m) => m.days_left > 0);
    s.intel.ops = (s.intel.ops ?? []).map((o) => ({ ...o, days_left: o.days_left - 1 })).filter((o) => o.days_left > 0);
  }

  const desk = deskOf(s);
  desk.speech_cd = Math.max(0, desk.speech_cd - 1);
  desk.inspect_cd = Math.max(0, desk.inspect_cd - 1);
  desk.spy_cd = Math.max(0, desk.spy_cd - 1);
  s.desk = desk;

  if (s.intel) s.intel.ultra_down_days = Math.max(0, s.intel.ultra_down_days - 1);

  const crises = crisesOf(s);
  s.crises = crises.map((c, index) => {
    const left = Math.max(0, c.days_left - 1);
    if (left > 0) return { ...c, days_left: left };
    const held = c.progress >= c.target;
    const h = s.headline;
    if (held) {
      h.national_will = clamp(h.national_will + 4, 0, 100);
      h.political_capital = clamp(h.political_capital + 2, 0, 100);
      h.war_support = clamp(h.war_support + 2, 0, 100);
      s.toasts.push(`守住了「${c.title}」：内阁和街头都松了一口气。`);
      pushDiary(s, `我们守住了${c.title}。这一仗总算没有白熬。`);
      summary.push({ kind: 'war', text: `危机结算：「${c.title}」守住了，国家意志与战争支持回升。` });
    } else {
      h.national_will = clamp(h.national_will - 8, 0, 100);
      h.political_capital = clamp(h.political_capital - 4, 0, 100);
      h.war_support = clamp(h.war_support - 5, 0, 100);
      s.politics.cabinet_unity = clamp(s.politics.cabinet_unity - 3, 0, 100);
      s.toasts.push(`失守「${c.title}」：${c.stakes || '局势正在滑向更坏的一边。'}`);
      pushDiary(s, `${c.title}失守。${c.stakes || '我得把局面重新扳回来。'}`);
      summary.push({ kind: 'war', text: `危机结算：「${c.title}」失守，${c.stakes || '国家意志重挫。'}` });
    }
    return nextCrisis(c, held, index);
  });
  newDayV4(s, summary);
  return summary;
}

/** 战地干预冷却：同一战区每类干预 5 天（契约 24 §3.3）。 */
const INTERVENE_COOLDOWN_DAYS = 5;

const INTERVENE_DEF: Record<string, { label: string; hours: number; slip: boolean; capital: number; fighters: number; effect: string }> = {
  air_support: { label: '紧急空军支援', hours: 1, slip: false, capital: 0, fighters: 25, effect: '未来 5 天该战区制空加成 +15%，压低我军伤亡' },
  rush_supply: { label: '红签急运补给', hours: 0, slip: true, capital: 1, fighters: 0, effect: '该战区准备度 +10%、稳住战线 5 天' },
  hold_order: { label: '电令就地死守', hours: 1, slip: false, capital: 0, fighters: 0, effect: '该战区切到死守要地，阻滞敌军推进' },
};

function interveneKey(theaterId: string, action: string): string {
  return `intervene_${theaterId}_${action}`;
}

/** 这一类干预还要冷却几天（0 = 可以用）。 */
function interveneCooldownLeft(s: State, theaterId: string, action: string): number {
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const cd = flags[interveneKey(theaterId, action)] as { day?: number } | undefined;
  return (cd?.day ?? -999) + INTERVENE_COOLDOWN_DAYS - s.time.day;
}

/** 某个地区交火双方的番号与兵力（从驻军里读，读不到就给个兜底番号）。 */
function battleSides(s: State, regionId: string): { attacker: string; defender: string; allied: number; axis: number } {
  const units = s.war.units.filter((u) => u.region === regionId);
  const alliedUnits = units.filter((u) => ALLIED_OWNERS.has(u.owner));
  const axisUnits = units.filter((u) => AXIS_OWNERS.has(u.owner));
  const sum = (list: typeof units): number => list.reduce((n, u) => n + (u.strength ?? 0), 0);
  const names = (list: typeof units, dflt: string): string => list.slice(0, 2).map((u) => u.name).join(' · ') || dflt;
  return {
    attacker: names(axisUnits, '德军'),
    defender: names(alliedUnits, '我军'),
    allied: sum(alliedUnits),
    axis: sum(axisUnits),
  };
}

/** 战地修正：制空 / 护航 / 准备度缺口，明牌告诉玩家为什么吃亏。 */
function battleModifiers(s: State, theaterId: string | null): string[] {
  const out: string[] = [];
  const dep = deploymentOf(s).theaters.find((t) => t.id === theaterId);
  const theater = s.war.theaters.find((t) => t.id === theaterId);
  if (dep && dep.air <= 0) out.push('没有空军掩护 −18%');
  else if (dep && dep.air <= 2) out.push('空军偏少 −8%');
  if (dep && dep.escorts <= 0 && theaterId === 'atlantic') out.push('护航缺口 −16%');
  if (theater && (theater.readiness ?? 0.5) < 0.45) out.push(`准备度只有 ${Math.round((theater.readiness ?? 0.5) * 100)}% −10%`);
  if (!out.length) out.push('制空与补给正常');
  return out;
}

/** 战地干预卡：能不能用、为什么不能用（契约 24 §3.3）。 */
function interventionsFor(s: State, theaterId: string | null): BattleIntervention[] {
  const id = theaterId ?? "";
  const hours = s.hours_left ?? 0;
  const slips = s.action_slips_left ?? SLIP_MAX;
  const fighters = s.war.air.fighters ?? 0;
  const capital = s.headline.political_capital;
  const mk = (action: string, label: string, costZh: string, effectZh: string, reason: string): BattleIntervention =>
    ({ id: action, label, cost_zh: costZh, effect_zh: effectZh, enabled: !reason, reason });
  return [
    mk('air_support', '紧急空军支援', '1 小时 · 战斗机库存 −25', '未来 5 天该战区制空加成 +15%，压低我军伤亡',
      interveneCooldownLeft(s, id, 'air_support') > 0
        ? `同一战区每类干预 5 天冷却：还要 ${interveneCooldownLeft(s, id, 'air_support')} 天`
        : hours < 1 ? '这一段没有时间了'
          : fighters < 25 ? `战斗机库存只剩 ${Math.round(fighters)}，不够 25` : ''),
    mk('rush_supply', '红签急运补给', '1 张本日办结 · 政治资本 −1', '立即恢复该战区准备度 +10%、稳住战线 5 天',
      interveneCooldownLeft(s, id, 'rush_supply') > 0
        ? `同一战区每类干预 5 天冷却：还要 ${interveneCooldownLeft(s, id, 'rush_supply')} 天`
        : slips < 1 ? '今天的 2 张红签已经用完'
          : capital < 1 ? '政权资本不够 1 点' : ''),
    mk('hold_order', '电令就地死守', '1 小时', '切换该战区为死守要地，阻滞敌军推进',
      interveneCooldownLeft(s, id, 'hold_order') > 0
        ? `同一战区每类干预 5 天冷却：还要 ${interveneCooldownLeft(s, id, 'hold_order')} 天`
        : hours < 1 ? '这一段没有时间了' : ''),
  ];
}

/** 战区姿态（契约 24 §2.1）：只认 4 档；旧存档的 counter / all_out 兼容映射成 attack。 */
function setPosture(s: State, theaterId: string, raw: Posture): string | undefined {
  const t = s.war.theaters.find((x) => x.id === theaterId);
  if (!t) return '没有这个战区';
  if (t.foreign) return `${t.name}是外国战区：只能给建议，不能下训令`;
  const id = normalizePostureId(raw);
  const allowed = allowedPosturesOf(t, s).find((p) => p.id === id);
  if (!allowed) return '没有这一档姿态';
  if (!allowed.enabled) return `${t.name}：${allowed.reason || '这一档现在不能选'}`;
  if (normalizePostureId(t.posture) === id) return `${t.name}已经是「${allowed.label}」`;
  if (!spendHours(s, 1)) return '这一段剩余时间不足';
  t.posture = id;
  t.allowed_postures = allowedPosturesOf(t, s);
  s.toasts.push(`${t.name}训令：${allowed.label}。${allowed.effect_short || ''}`);
  noteSummary(s, { kind: 'war', text: `${t.name}改令「${allowed.label}」。` });
  pushDiary(s, `给${t.name}下了新训令：${allowed.label}。`);
  return undefined;
}

/** 战地紧急干预（契约 24 §3.3）：真实扣小时 / 红签 / 战机，立竿见影改战区与推进条。 */
function battleIntervene(s: State, battleId: string, theaterId: string, action: string): string | undefined {
  const hit = battleOf(s, battleId);
  if (!hit) return '这个战场已经不在激战名单里';
  const id = theaterId || hit.theater_id || '';
  const theater = s.war.theaters.find((t) => t.id === id);
  if (!theater) return '找不到这个战场所属的战区';
  const def = INTERVENE_DEF[action];
  if (!def) return '没有这种战地指令';
  const left = interveneCooldownLeft(s, id, action);
  if (left > 0) return `${def.label}还在冷却：同一战区每类干预 5 天一次，还要 ${left} 天`;
  const slips = s.action_slips_left ?? SLIP_MAX;
  if (def.slip && slips < 1) return '今天的 2 张红签已经用完';
  if (def.slip && s.headline.political_capital < def.capital) return `贴红签要 ${def.capital} 点政权资本，现在不够`;
  if (def.fighters > 0 && (s.war.air.fighters ?? 0) < def.fighters) return `战斗机库存只剩 ${Math.round(s.war.air.fighters ?? 0)}，不够 ${def.fighters}`;
  if (def.hours > 0 && !spendHours(s, def.hours)) return '这一段剩余时间不足';

  if (def.slip) {
    s.action_slips_left = Math.max(0, slips - 1);
    spendCapital(s, def.capital);
  }
  if (def.fighters > 0) s.war.air.fighters = Math.max(0, Math.round((s.war.air.fighters ?? 0) - def.fighters));

  const raw = (s.bulletin?.active_battles ?? []).find((x) => (x.id && x.id === hit.id) || x.region_id === hit.region_id) ?? null;
  const b = raw ?? hit;
  if (action === 'air_support') {
    theater.readiness = bump01(theater.readiness ?? 0.5, 0.02);
    b.allied_power = Math.round((b.allied_power ?? 50) + 15);
  } else if (action === 'rush_supply') {
    theater.readiness = bump01(theater.readiness ?? 0.5, 0.1);
    b.allied_power = Math.round((b.allied_power ?? 50) + 8);
  } else {
    const hold = allowedPosturesOf(theater, s).find((p) => p.id === 'hold');
    if (hold && hold.enabled) theater.posture = 'hold';
    theater.readiness = bump01(theater.readiness ?? 0.5, -0.02);
    b.allied_power = Math.round((b.allied_power ?? 50) + 5);
  }
  const axis = b.axis_power ?? 50;
  b.progress = Math.round((b.allied_power / Math.max(1, b.allied_power + axis)) * 100);
  b.interventions = interventionsFor(s, id);

  const flags = (s.flags ?? {}) as Record<string, unknown>;
  flags[interveneKey(id, action)] = { day: s.time.day };
  s.flags = flags;

  s.toasts.push(`战地指令「${def.label}」已下达：${b.region_name} · ${def.effect}。`);
  noteSummary(s, { kind: 'war', text: `${b.region_name}：${def.label}，${def.effect}。` });
  pushDiary(s, `对${b.region_name}下达战地指令：${def.label}。`);
  return undefined;
}
/** 推进一个时段：换钟点、递呈文、记简报。 */
function advance(s: State): string | undefined {
  if (s.scene) return '场景进行中，先完成场景';
  const phase = nextPhase(s.time.phase);
  const summary: PhaseSummaryItem[] = [];
  if (phase === 'morning') {
    s.time.day += 1;
    s.time.date = addDays(s.time.date, 1);
    s.time.weekday = parseDate(s.time.date).weekday;
    summary.push(...newDay(s));
    pushDiary(s, DIARY_LINES[s.time.day % DIARY_LINES.length] ?? '');
    s.toasts.push(TOASTS[s.time.day % TOASTS.length] ?? '');
    // 新的一天：数值轻微漂移，让顶栏"活"起来
    const h = s.headline;
    h.national_will = drift(h.national_will, 1.5);
    h.political_capital = drift(h.political_capital, 1.5);
    h.war_support = drift(h.war_support, 1.5);
    h.tonnage = Math.round(clamp(h.tonnage - Math.random() * 0.06, 0, 40) * 100) / 100;
    s.mind.valence = Math.round(clamp(s.mind.valence + (Math.random() - 0.5) * 0.06, -1, 1) * 100) / 100;
    s.mind.activation = Math.round(clamp(s.mind.activation + (Math.random() - 0.5) * 0.06, 0, 1) * 100) / 100;
    s.body.energy = Math.round(clamp(s.body.energy + (Math.random() - 0.45) * 0.08, 0, 1) * 100) / 100;
    s.mind.sleep_debt = Math.round(clamp(s.mind.sleep_debt + (Math.random() - 0.4) * 0.3, 0, 12) * 10) / 10;
  }
  s.time.phase = phase;
  s.time.tick = (s.time.tick + 1) % 4;
  const clock = PHASE_CLOCK[phase];
  s.time.time = clock.time;
  s.phase_clock = { hour: clock.hour, label: clock.label, range: clock.range, day_progress: clock.progress };
  applySchedule(s);

  // 递一份这个时段的呈文（红盒子有上限：待决件满 8 份就停递）
  const pendingN = s.box.filter((b) => b.requires_decision && !b.read).length;
  const pool = SUBMISSIONS[phase];
  const pick = pool[(s.time.day + s.time.tick) % pool.length];
  if (pick && pendingN < 8) {
    const id = `m_${s.time.day}_${phase}_${s.box.length}`;
    s.box.unshift({
      id, title: pick.title, from: pick.from, date: s.time.date, kind: pick.kind,
      urgent: pick.urgent, requires_decision: true, scene: '', read: false,
      preview: pick.body.slice(0, 26) + '……', body: pick.body,
      // V4：选项明牌赞成 / 反对 + 性格倾向；红签只给执行类政务
      allow_action_slip: pick.allowSlip, allow_styles: pick.allowSlip,
      options: pick.options.map((o) => ({
        id: o.id, label: o.label, hint: o.hint, pros: [...o.pros], cons: [...o.cons], tone: o.tone,
        impact: o.impact.map((x) => ({ ...x })),
        disabled: o.disabled === true,
        disabled_reason: o.disabled_reason ?? '',
        mood_fit: optionMoodOf(o as unknown as BoxOption, null, s).fit,
        mood_fit_note: optionMoodOf(o as unknown as BoxOption, null, s).note,
      })),
      due: addDays(s.time.date, 2), days_left: 2, hours: 1,
    });
    if (s.box.length > 12) s.box.length = 12;
    summary.push({ kind: 'box', text: `${pick.from}递来《${pick.title}》，等你批示。` });
  } else if (pendingN >= 8) {
    summary.push({ kind: 'box', text: '红盒子已经堆满：新的呈文递不进来了。' });
  }

  // 前线：某条战线推进或受损
  const fronts = s.war.fronts;
  if (fronts.length) {
    const f = fronts[(s.time.day + s.time.tick) % fronts.length];
    const up = Math.random() > 0.45;
    f.progress = Math.round(clamp(f.progress + (up ? 0.05 : -0.04), 0, 1) * 100) / 100;
    f.active = true;
    maybeFlipTerritory(s, f);
    const where = s.war.regions.find((r) => r.id === f.a)?.name ?? f.a;
    summary.push({ kind: 'war', text: up ? `前线推进：${where}一线的我军压上去了一截。` : `前线吃紧：${where}一线被压了回来。` });
  }

  // 家人 / 心理
  const fam = s.people.find((p) => p.id === 'clementine') ?? s.people[0];
  if (phase === 'night' && fam) summary.push({ kind: 'family', text: `${fam.short || fam.name}从查特韦尔捎来口信，问你今晚回不回去。` });
  if (s.mind.sleep_debt >= 3) summary.push({ kind: 'mind', text: `睡眠债 ${s.mind.sleep_debt.toFixed(1)} 小时：认知与情绪正在承压。` });
  else if (phase === 'morning') summary.push({ kind: 'mind', text: `昨夜睡了 ${s.body.last_sleep.hours.toFixed(1)} 小时，精力 ${Math.round(s.body.energy * 100)}%。` });
  if (phase === 'evening') summary.push({ kind: 'intel', text: '布莱切利园送来一份新评估，等你判断真伪。' });

  s.phase_summary = summary.slice(0, 5);
  return undefined;
}

/** 拆阅：挂场景就打开场景（要花小时），否则标记已读。 */
function openBox(s: State, id: string): string | undefined {
  const b = s.box.find((x) => x.id === id);
  if (!b) return '这份文件已经不在盒子里了';
  const need = b.hours ?? 1;
  if (b.scene) {
    if (!spendHours(s, need)) return '这一段剩余时间不足';
    b.read = true;
    const sc = mockScene();
    sc.id = b.scene;
    sc.title = b.title;
    s.scene = sc;
    return undefined;
  }
  b.read = true;
  return undefined;
}

function choose(s: State, sceneId: string, optionId: string): string | undefined {
  const sc = s.scene;
  if (!sc || sc.id !== sceneId) return '场景已关闭';
  const opt = sc.options.find((o) => o.id === optionId);
  if (!opt) return '无此选项';
  if (opt.locked) return opt.lock_reason || '该选项不可选';

  s.scene = null;
  for (const b of s.box) if (b.scene === sceneId) b.read = true;

  const d = parseDate(s.time.date);
  s.toasts.push(`${d.year}年${d.month}月${d.day}日：${sc.title} · ${opt.label}`);
  pushDiary(s, `${sc.title}。${opt.label}。`);

  // 语气 → 情绪/政治的轻微后果（真实效果由后端剧本 @effects 决定）
  if (opt.tone === 'manic') {
    s.mind.valence = Math.round(clamp(s.mind.valence + 0.12, -1, 1) * 100) / 100;
    s.mind.activation = Math.round(clamp(s.mind.activation + 0.1, 0, 1) * 100) / 100;
  } else if (opt.tone === 'depressive') {
    s.mind.valence = Math.round(clamp(s.mind.valence - 0.1, -1, 1) * 100) / 100;
  } else if (opt.tone === 'mixed') {
    s.mind.activation = Math.round(clamp(s.mind.activation + 0.08, 0, 1) * 100) / 100;
    s.mind.valence = Math.round(clamp(s.mind.valence - 0.06, -1, 1) * 100) / 100;
  }
  s.headline.political_capital = drift(s.headline.political_capital, 2);
  return undefined;
}

/** 人物互动：共进晚餐 / 亲笔写信 / 倾诉 / 召见 / 便笺 / 邀宴。 */
function personAction(s: State, personId: string, actionId: string): string | undefined {
  const p = s.people.find((x) => x.id === personId);
  if (!p) return '找不到这个人';
  if (!p.alive) return `${p.short || p.name}已经不在了`;
  const act: PersonAction | undefined = actionsOf(p, s).find((a) => a.id === actionId);
  if (!act) return '没有这个动作';
  if (!act.available) return act.reason || '现在做不了';
  if (!windowOpen(act.window, s.time.phase)) return windowReason(act.label, act.window) || '现在不是时候';
  if (!spendHours(s, act.hours || 0)) return '这一段剩余时间不足';
  s.headline.political_capital = Math.max(0, Math.round((s.headline.political_capital - (act.cost_cap || 0)) * 10) / 10);

  const cd = ACTION_COOLDOWN[actionId] ?? 3;
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const map = (flags.person_cd ?? {}) as Record<string, number>;
  map[`${personId}:${actionId}`] = cd;
  flags.person_cd = map;
  s.flags = flags;
  // 冷却写回动作表：人自己带着一份（否则明天不会递减），邀约的把握按关系重算
  p.actions = (p.actions?.length ? p.actions : defaultActionsOf(p)).map((a) =>
    (a.id === actionId
      ? { ...a, cooldown_left: cd, available: false, reason: `还要等 ${cd} 天` }
      : { ...a, ...(isInvite(a) ? { odds: deriveInviteOdds(p) } : {}) }));

  // 邀约：对方可以婉拒。婉拒只弹一条 toast，不改关系。
  if (isInvite(act)) {
    const odds = inviteOddsOf(act, p);
    const pAccept = odds === '十拿九稳' ? 0.92 : odds === '多半会来' ? 0.7 : odds === '没把握' ? 0.4 : 0.15;
    if (Math.random() > pAccept) {
      const who = p.short || p.name;
      const line = `${who}婉拒了「${act.label}」：${/妻|女|子|家人/.test(p.role) ? '家里这阵子不方便。' : '近来抽不开身，改日再约。'}`;
      p.recent_note = line;
      s.toasts.push(line);
      pushDiary(s, line);
      return undefined;
    }
  }

  // 效果：按动作给一点具体变化
  const up = (v: number, d: number): number => Math.round(clamp(v + d, 0, 100) * 10) / 10;
  let note = '';
  switch (actionId) {
    case 'dine':
      p.intimacy = up(p.intimacy, 4); p.trust = up(p.trust, 2); p.resentment = up(p.resentment, -3);
      s.body.energy = Math.round(clamp(s.body.energy + 0.04, 0, 1) * 100) / 100;
      note = `与${p.short || p.name}同桌吃了一顿饭。`;
      break;
    case 'letter':
      p.intimacy = up(p.intimacy, 2); p.trust = up(p.trust, 2);
      note = `给${p.short || p.name}写了一封亲笔信。`;
      break;
    case 'confide':
      p.intimacy = up(p.intimacy, 5); p.trust = up(p.trust, 3); p.resentment = up(p.resentment, -2);
      s.mind.valence = Math.round(clamp(s.mind.valence + 0.08, -1, 1) * 100) / 100;
      s.mind.severity = Math.round(clamp(s.mind.severity - 0.04, 0, 1) * 100) / 100;
      note = `把心事说给${p.short || p.name}听。`;
      break;
    case 'chartwell_time':
      p.intimacy = up(p.intimacy, 4); p.resentment = up(p.resentment, -5);
      s.mind.valence = Math.round(clamp(s.mind.valence + 0.12, -1, 1) * 100) / 100;
      s.mind.severity = Math.round(clamp(s.mind.severity - 0.07, 0, 1) * 100) / 100;
      s.body.energy = Math.round(clamp(s.body.energy + 0.06, 0, 1) * 100) / 100;
      note = `回查特韦尔砌了半堵墙，在园子里走了两圈。`;
      break;
    case 'summon':
      p.trust = up(p.trust, 4); p.resentment = up(p.resentment, -4); p.respect = up(p.respect, 2);
      note = `召${p.short || p.name}到书房谈了一刻钟。`;
      break;
    case 'note':
      p.respect = up(p.respect, 2); p.trust = up(p.trust, 2); p.resentment = up(p.resentment, -2);
      note = `给${p.short || p.name}写了一张便笺。`;
      break;
    case 'dinner':
      p.resentment = up(p.resentment, -8); p.intimacy = up(p.intimacy, 5); p.trust = up(p.trust, 4);
      note = `在唐宁街请${p.short || p.name}吃了一顿晚饭。`;
      break;
    default:
      note = `与${p.short || p.name}见了一面。`;
  }
  p.recent_note = note;
  s.toasts.push(note);
  pushDiary(s, note);
  return undefined;
}

/** 宠物互动：不耗小时，每天一次，略减压力。 */
function petInteract(s: State, pet: string): string | undefined {
  if (!['rufus', 'nelson', 'toby'].includes(pet)) return '没有这只宠物';
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const day = String(flags.pet_day ?? '');
  if (day === `${s.time.date}|${pet}`) return '它今天已经陪你待过了';
  flags.pet_day = `${s.time.date}|${pet}`;
  s.flags = flags;
  s.mind.valence = Math.round(clamp(s.mind.valence + 0.03, -1, 1) * 100) / 100;
  s.mind.severity = Math.round(clamp(s.mind.severity - 0.015, 0, 1) * 100) / 100;
  const lines = PET_REPLY[pet] ?? ['它抬头看了你一眼。'];
  const text = lines[(s.time.day + s.time.tick) % lines.length];
  s.toasts.push(text);
  return undefined;
}

function round1(v: number): number {
  return Math.round(v * 10) / 10;
}

function bump(v: number, delta: number, lo = 0, hi = 100): number {
  return round1(clamp(v + delta, lo, hi));
}

function bump01(v: number, delta: number): number {
  return Math.round(clamp(v + delta, 0, 1) * 1000) / 1000;
}

function hashOf(...parts: string[]): number {
  let h = 2166136261;
  for (const part of parts) {
    for (let i = 0; i < part.length; i++) h = Math.imul(h ^ part.charCodeAt(i), 16777619);
  }
  return Math.abs(h);
}

function noteSummary(s: State, item: PhaseSummaryItem): void {
  s.phase_summary = [item, ...(s.phase_summary ?? [])].slice(0, 5);
}

function refreshUrgency(c: Crisis): void {
  const ratio = c.progress / Math.max(1, c.target);
  c.urgency = c.days_left <= 3 || ratio < 0.35 ? 'critical' : c.days_left <= 7 || ratio < 0.6 ? 'high' : 'watch';
}

/** 推动一条危机；trend 记录本次行动带来的变化，危机条会立刻显示箭头。 */
function moveCrisis(s: State, id: string, delta: number): void {
  const c = (s.crises ?? []).find((x) => x.id === id);
  if (!c || !delta) return;
  c.progress = round1(clamp(c.progress + delta, 0, c.target));
  c.trend = round1(delta);
  refreshUrgency(c);
}

function spendCapital(s: State, cost: number): boolean {
  if (cost <= 0) return true;
  if (s.headline.political_capital < cost) return false;
  s.headline.political_capital = bump(s.headline.political_capital, -cost);
  return true;
}

function capitalCostOf(opt: BoxOption): number {
  const m = /资本\s*[-−]\s*(\d+(?:\.\d+)?)/.exec(opt.hint ?? '');
  return m ? Number(m[1]) : 0;
}

function crisisForBox(b: BoxItem): string | undefined {
  if (/装备|战区|空袭|军|法国/.test(b.title)) return 'dunkirk_window';
  if (/船|码头|生产|工厂|吨位/.test(b.title)) return 'atlantic_lifeline';
  if (/内阁|贷款|美国|阁员/.test(b.title)) return 'cabinet_appeasers';
  return undefined;
}

/** 呈文选项的 mock 后果；mult 用来落实朱笔放大与阁员办偏。 */
function applyBoxOption(s: State, b: BoxItem, opt: BoxOption, mult: number): string {
  const h = s.headline;
  const p = s.politics;
  const id = opt.id;
  let note = opt.label;

  if (/步兵装备/.test(b.title)) {
    const line = s.war.production.find((x) => x.id === 'inf_eq');
    if (id === 'approve') {
      if (line) line.stock = Math.round(line.stock + 2200 * mult);
      h.war_support = bump(h.war_support, 1 * mult);
      moveCrisis(s, 'dunkirk_window', 4 * mult);
      note = '步兵装备库存明显回升';
    } else if (id === 'half') {
      if (line) line.stock = Math.round(line.stock + 1100 * mult);
      moveCrisis(s, 'dunkirk_window', 2 * mult);
      note = '步兵装备只补了一半';
    } else {
      p.cabinet_unity = bump(p.cabinet_unity, -0.5);
      note = '军需大臣把这次驳回记在了心里';
    }
  } else if (/影子工厂/.test(b.title)) {
    const line = s.war.production.find((x) => x.id === 'fighter');
    if (id === 'approve') {
      if (line) {
        line.efficiency = bump01(line.efficiency, 0.05 * mult);
        line.stock = Math.round(line.stock + 120 * mult);
      }
      s.war.air.fighters = Math.round(s.war.air.fighters + 40 * mult);
      note = '战斗机产线与库存同时提速';
    } else if (id === 'two') {
      if (line) {
        line.efficiency = bump01(line.efficiency, 0.025 * mult);
        line.stock = Math.round(line.stock + 60 * mult);
      }
      s.war.air.fighters = Math.round(s.war.air.fighters + 18 * mult);
      note = '只先改两座：产量涨了一半';
    } else {
      const beaver = s.people.find((x) => x.id === 'beaverbrook');
      if (beaver) beaver.resentment = bump(beaver.resentment, 6);
      note = '影子工厂被驳回，比弗布鲁克把门摔上了';
    }
  } else if (/候命训令/.test(b.title)) {
    const theater = s.war.theaters.find((x) => x.id === 'france');
    if (id === 'reinforce') {
      if (theater) {
        theater.posture = 'hold';
        theater.control = bump01(theater.control, 0.04 * mult);
        theater.readiness = bump01(theater.readiness ?? 0.5, 0.04);
      }
      s.war.air.fighters = Math.max(0, Math.round(s.war.air.fighters - 30));
      spendCapital(s, 2);
      moveCrisis(s, 'dunkirk_window', 6 * mult);
      note = '炮弹与战机先顶上了海峡一线，战线稳住了';
    } else if (id === 'holdline') {
      if (theater) {
        theater.posture = 'hold';
        theater.readiness = bump01(theater.readiness ?? 0.5, -0.02);
      }
      moveCrisis(s, 'dunkirk_window', 4 * mult);
      note = '沿阿拉斯—海峡一线掘壕固守，伤亡会涨但装甲冲不动';
    } else {
      note = '前线照旧执行旧训令';
    }
  } else if (/法国战区/.test(b.title)) {
    const theater = s.war.theaters.find((x) => x.id === 'france');
    if (id === 'allow') {
      if (theater) {
        theater.posture = 'counter';
        theater.readiness = bump01(theater.readiness ?? 0.5, -0.06);
      }
      moveCrisis(s, 'dunkirk_window', 6 * mult);
      note = '法国战区转入局部反击';
    } else {
      if (theater) {
        theater.posture = 'defend';
        theater.readiness = bump01(theater.readiness ?? 0.5, 0.03 * mult);
      }
      moveCrisis(s, 'dunkirk_window', 2 * mult);
      note = '法国战区继续坚守整备';
    }
  } else if (/美国贷款/.test(b.title)) {
    if (id === 'push') {
      s.war.diplomacy.usa = bump(s.war.diplomacy.usa, 5 * mult);
      h.war_support = bump(h.war_support, 1 * mult);
      note = '华盛顿的态度有所松动';
    } else if (id === 'quiet') {
      s.war.diplomacy.usa = bump(s.war.diplomacy.usa, 2 * mult);
      note = '口信带到了，华盛顿还在掂量';
    } else {
      s.war.diplomacy.usa = bump(s.war.diplomacy.usa, -3);
      note = '回绝了美国人的试探，华盛顿记了一笔';
    }
  } else if (/空袭/.test(b.title)) {
    if (id === 'reserve') {
      s.war.air.losses_week = Math.max(0, Math.round(s.war.air.losses_week - 8 * mult));
      s.war.air.air_superiority = bump01(s.war.air.air_superiority, 0.02 * mult);
      moveCrisis(s, 'dunkirk_window', 2 * mult);
      note = '战斗机预备队保住了';
    } else {
      s.war.air.air_superiority = bump01(s.war.air.air_superiority, 0.04 * mult);
      s.war.air.losses_week = Math.round(s.war.air.losses_week + 10);
      moveCrisis(s, 'dunkirk_window', 4 * mult);
      note = '空军全力迎战，战果与损失一起放大';
    }
  } else if (/码头/.test(b.title)) {
    if (id === 'pay') {
      h.public = bump(h.public, 4 * mult);
      h.war_support = bump(h.war_support, 1 * mult);
      moveCrisis(s, 'atlantic_lifeline', 3 * mult);
      note = '码头复工，舆情回暖';
    } else if (id === 'hard') {
      h.public = bump(h.public, -5);
      p.cabinet_unity = bump(p.cabinet_unity, -2);
      const bevin = s.people.find((x) => x.id === 'bevin');
      if (bevin) { bevin.resentment = bump(bevin.resentment, 8); bevin.trust = bump(bevin.trust, -4); }
      note = '码头立刻复工，工党与街头都记了仇';
    } else {
      h.public = bump(h.public, 1 * mult);
      note = '先去谈判，罢工暂时没有扩大';
    }
  } else if (/克莱门汀/.test(b.title)) {
    const clementine = s.people.find((x) => x.id === 'clementine');
    if (id === 'reply') {
      if (clementine) {
        clementine.intimacy = bump(clementine.intimacy, 4 * mult);
        clementine.resentment = bump(clementine.resentment, -3);
      }
      s.mind.valence = bump01(s.mind.valence * 0.5 + 0.5, 0.04 * mult) * 2 - 1;
      note = '给克莱门汀回了信';
    } else if (id === 'call') {
      if (clementine) {
        clementine.intimacy = bump(clementine.intimacy, 3 * mult);
        clementine.resentment = bump(clementine.resentment, -6);
      }
      s.mind.valence = bump01(s.mind.valence * 0.5 + 0.5, 0.03 * mult) * 2 - 1;
      note = '在电话里听她念了十分钟园子里的事';
    } else if (id === 'send') {
      spendCapital(s, 1);
      if (clementine) clementine.intimacy = bump(clementine.intimacy, 2 * mult);
      const mary = s.people.find((x) => x.id === 'mary');
      if (mary) mary.intimacy = bump(mary.intimacy, 3);
      note = '让人送了一束玫瑰回家';
    } else {
      note = '把短笺留到了明天';
    }
  } else if (/睡眠/.test(b.title)) {
    if (id === 'obey') {
      s.mind.sleep_debt = round1(clamp(s.mind.sleep_debt - 1.2 * mult, 0, 12));
      s.mind.cognition = bump01(s.mind.cognition, -0.02);
      note = '听了莫兰的话，睡眠债回落';
    } else {
      s.mind.sleep_debt = round1(clamp(s.mind.sleep_debt + 0.6, 0, 12));
      note = '把医生的提醒扔在一边';
    }
  } else {
    const positive = /approve|allow|push|commit|pay|reply|obey|reserve/.test(id);
    if (positive) {
      h.national_will = bump(h.national_will, 1 * mult);
      const crisis = crisisForBox(b);
      if (crisis) moveCrisis(s, crisis, 2 * mult);
    }
  }
  return note;
}

/**
 * 红盒子批红（V4 契约 1.1）：常规批示，或贴一张「本日办结」红签强推。
 * 「交阁员办」这个自相矛盾的万能外壳已彻底废除。
 */
function decideBox(s: State, boxId: string, optionId: string, style: DecideStyle, actionSlip: boolean): string | undefined {
  const b = s.box.find((x) => x.id === boxId);
  if (!b) return '这份文件已经不在盒子里了';
  if (b.requires_decision === false) return '这份呈文已经批示过了';
  const opt = (b.options ?? []).find((o) => o.id === optionId);
  if (!opt) return '没有这个批示';
  const off = optionDisabledOf(opt);
  if (off.disabled) return off.reason || '这一手现在批不了：前线需要新指令或增援';
  if (style !== 'normal' && style !== 'push') return '没有这种批示方式';
  const slip = actionSlip || style === 'push';
  if (slip && !allowsActionSlip(b)) return '这份文件不是执行类政务，不能贴「本日办结」红签';
  const slipsLeft = s.action_slips_left ?? SLIP_MAX;
  if (slip && slipsLeft < 1) return '今天的 2 张红签已经用完';
  if (slip && s.headline.political_capital < SLIP_COST_CAPITAL) return `贴红签要 ${SLIP_COST_CAPITAL} 点政权资本，现在不够`;

  const need = b.hours ?? 1;
  if (!spendHours(s, need)) return '这一段剩余时间不足';

  let mult = 1;
  if (slip) {
    // 红签：1 张红签 + 1 点资本，强力放大收益并推进危机；微增主管阁员怨气与丘吉尔压力
    mult = 1.6 * (isElevated(s.mind.episode) ? 1.3 : 1);
    s.action_slips_left = Math.max(0, slipsLeft - 1);
    spendCapital(s, SLIP_COST_CAPITAL);
    s.mind.activation = bump01(s.mind.activation, 0.04);
    s.mind.allostatic = bump01(s.mind.allostatic, 0.03);
    s.mind.hubris = bump01(s.mind.hubris ?? 0, 0.03);
    const sponsor = s.people.find((p) => p.role === b.from || p.name.includes(b.from));
    if (sponsor) sponsor.resentment = bump(sponsor.resentment, 1.5);
    moveCrisis(s, crisisForBox(b) ?? '', 3);
  }

  spendCapital(s, capitalCostOf(opt));
  const note = applyBoxOption(s, b, opt, mult);
  b.read = true;
  b.requires_decision = false;

  // ---- 性格与心境共振（契约 1.6）----
  const mood = optionMoodOf(opt, b, s);
  const tone = optionToneOf(opt, b);
  let resonance = '';
  if (mood.fit === 'match') {
    s.mind.day_stress = Math.max(0, round1((s.mind.day_stress ?? 40) - 3));
    s.body.energy = bump01(s.body.energy, 0.03);
    s.mind.valence = Math.round(clamp(s.mind.valence + 0.02, -1, 1) * 100) / 100;
    resonance = '正合心意，痛快解压';
  } else if (mood.fit === 'clash') {
    const doubled = isElevated(s.mind.episode);
    s.mind.day_stress = Math.min(100, round1((s.mind.day_stress ?? 40) + (doubled ? 8 : 5)));
    s.body.energy = bump01(s.body.energy, -0.03);
    if (doubled) s.mind.activation = bump01(s.mind.activation, 0.03);
    resonance = '违背脾气，憋火涨压';
  }
  if (tone === 'bold' && (s.mind.episode === 'depression' || s.mind.episode === 'mixed')) {
    s.body.energy = bump01(s.body.energy, -0.04);
    resonance = resonance || '低落期硬撑强硬，额外耗精力';
  }

  const styleZh = slip ? '贴「本日办结」红签' : '常规批示';
  s.toasts.push(`${styleZh}《${b.title}》：${note}。${resonance ? `${resonance}。` : ''}`);
  if (slip) noteSummary(s, { kind: 'politics', text: `《${b.title}》贴了「本日办结」红签：效果放大，主管阁员与丘吉尔压力都涨了一点。` });
  if (resonance) noteSummary(s, { kind: 'mind', text: `${mood.note || resonance}（${b.title} · ${opt.label}）。` });
  pushDiary(s, `${styleZh}《${b.title}》：${opt.label}。${note}。${resonance ? `${resonance}。` : ''}`);
  // 兑现对阁员的私下承诺（契约 1.4）
  fulfillDeals(s, b);
  s.mind.play_effects = fallbackPlayEffects(s.mind);
  return undefined;
}

/** 私下承诺的兑现判定（契约 1.4）：批过对应领域的呈文就算兑现。 */
function fulfillDeals(s: State, b: BoxItem): void {
  const cab = cabinetOf(s);
  if (!cab.deals_active.length) return;
  const text = `${b.title} ${b.from}`;
  const rules: Record<string, RegExp> = {
    labour_budget: /劳工|配给|工资|罢工|码头|工党|步兵装备/,
    air_priority: /空军|雷达|战斗机|空袭|飞机|影子工厂/,
    navy_escort: /护航|商船|船坞|海军|潜艇|吨位/,
    cabinet_voice: /外交|和谈|内阁|贷款|美国|墨索里尼/,
  };
  for (const d of cab.deals_active) {
    if (d.fulfilled) continue;
    const re = rules[d.promise];
    if (!re || !re.test(text)) continue;
    d.fulfilled = true;
    const p = s.people.find((x) => x.id === d.person);
    if (p) {
      p.trust = bump(p.trust, 6);
      p.resentment = bump(p.resentment, -8);
      p.recent_note = `承诺兑现：${d.promise_zh}。`;
    }
    s.politics.cabinet_unity = bump(s.politics.cabinet_unity, 2);
    s.toasts.push(`对${d.person_name}的承诺兑现了：「${d.promise_zh}」。`);
    pushDiary(s, `我兑现了对${d.person_name}的承诺：${d.promise_zh}。`);
  }
  s.cabinet = cab;
}

/** 在办提案落地（mock 的最小后果）。 */
function landProposal(s: State, p: Proposal): void {
  p.open = false;
  p.days_left = 0;
  if (/护航|船|海/.test(p.title)) {
    s.war.naval.escorts += 2;
    moveCrisis(s, 'atlantic_lifeline', 6);
  } else if (/雷达|空军|战斗/.test(p.title)) {
    s.war.air.air_superiority = bump01(s.war.air.air_superiority, 0.04);
    moveCrisis(s, 'dunkirk_window', 5);
  } else {
    s.headline.national_will = bump(s.headline.national_will, 2);
  }
  const line = `《${p.title}》落地了。`;
  s.toasts.push(line);
  pushDiary(s, line);
}

/** 贴一张「本日办结」红签到产线 / 科研 / 提案 / 情报上（契约 1.1）。 */
function useActionSlip(s: State, kind: SlipTargetKind, id: string): string | undefined {
  const left = s.action_slips_left ?? SLIP_MAX;
  if (left < 1) return '今天的 2 张红签已经用完';
  if (s.headline.political_capital < SLIP_COST_CAPITAL) return `贴红签要 ${SLIP_COST_CAPITAL} 点政权资本，现在不够`;

  let note = '';
  if (kind === 'production') {
    const line = s.war.production.find((p) => p.id === id);
    if (!line) return '没有这条产线';
    line.efficiency = bump01(line.efficiency, 0.08);
    line.stock = Math.round(line.stock + Math.max(20, line.need * 0.12));
    note = `${line.name}效率 +0.08，立刻补了一笔应急产出`;
  } else if (kind === 'research') {
    const a = s.war.research.active.find((x) => x.id === id);
    if (!a) return '没有这项进行中的研究';
    const before = a.days_left;
    const total = Math.max(1, Math.round(before / Math.max(0.05, 1 - a.progress)));
    a.days_left = Math.max(0, before - 12);
    a.progress = Math.min(1, Math.round((a.progress + 12 / total) * 1000) / 1000);
    // 催办会压低把握：每催一次降一档
    a.rushed = (a.rushed ?? 0) + 1;
    a.band = RESEARCH_BANDS[Math.min(RESEARCH_BANDS.length - 1, RESEARCH_BANDS.indexOf(researchBandOf(a.band)) + 1)];
    a.note = `已被红签催办 ${a.rushed} 次：赶工压低了把握。`;
    note = `${a.name}进度立推进 12 天（还剩 ${a.days_left} 天），但把握降了一档`;
  } else if (kind === 'proposal') {
    const p = (s.proposals ?? []).find((x) => x.id === id && x.open);
    if (!p) return '没有这项在办提案';
    p.days_left = Math.max(0, p.days_left - 5);
    note = `《${p.title}》提前 5 天落地`;
    if (p.days_left <= 0) landProposal(s, p);
  } else {
    const a = s.intel?.assessments.find((x) => x.id === id);
    if (!a) return '没有这份情报评估';
    if (a.state !== 'pending') return '这份评估已经核实过了';
    a.state = 'verified';
    a.confidence_band = Math.min(2, (a.confidence_band ?? 1) + 1) as Band;
    a.verdict = '红签压上去，布莱切利园连夜核实：这份断言站得住。';
    note = `《${a.question}》立即核实完毕`;
  }

  s.action_slips_left = left - 1;
  spendCapital(s, SLIP_COST_CAPITAL);
  s.toasts.push(`贴「本日办结」红签：${note}。`);
  noteSummary(s, { kind: 'war', text: `「本日办结」红签：${note}。` });
  return undefined;
}

/** 战略预备队跨战区调防（契约 1.3）：拆东墙补西墙。 */
function redeploy(s: State, asset: RedeployAsset, from: string, to: string, amount: number): string | undefined {
  if (!ASSETS.includes(asset)) return '没有这种部队';
  if (from === to) return '调出与调入不能是同一个战区';
  if (!Number.isInteger(amount) || amount < 1 || amount > REDEPLOY_MAX) return `一次最多调拨 ${REDEPLOY_MAX} 支`;
  const dep = deploymentOf(s);
  const src = dep.theaters.find((t) => t.id === from);
  const dst = dep.theaters.find((t) => t.id === to);
  if (!src || !dst) return '找不到这个战区';
  if (src[asset] < amount) return `${src.name}的${ASSET_ZH[asset]}不够（只有 ${src[asset]} 支）`;

  src[asset] -= amount;
  const days = asset === 'divisions' ? 4 : 3;
  dep.in_transit.push({
    id: `tr_${s.time.day}_${s.time.tick}_${dep.in_transit.length}`,
    asset, asset_zh: ASSET_ZH[asset], amount, from, to, days_left: days,
  });
  s.war.deployment = dep;

  // 直接风险：抽走本土空军 / 大西洋护航立刻吃紧
  if (asset === 'air' && from === 'home') {
    s.war.air.air_superiority = bump01(s.war.air.air_superiority, -0.03 * amount);
    moveCrisis(s, 'dunkirk_window', -2 * amount);
  }
  if (asset === 'escorts' && from === 'atlantic') {
    s.war.naval.sinkings_week = Math.round((s.war.naval.sinkings_week + 0.01 * amount) * 100) / 100;
    moveCrisis(s, 'atlantic_lifeline', -2 * amount);
  }
  const theater = s.war.theaters.find((t) => t.id === to);
  if (theater) {
    theater.readiness = bump01(theater.readiness ?? 0.5, 0.02 * amount);
    theater.morale = bump01(theater.morale, 0.01 * amount);
  }

  const line = `从${src.name}调 ${amount} 支${ASSET_ZH[asset]}去${dst.name}，${days} 天后到位。`;
  const risk = redeployRisk(from, asset);
  s.toasts.push(line);
  s.toasts.push(risk);
  noteSummary(s, { kind: 'war', text: `${line}${risk}` });
  pushDiary(s, `${line}${risk}`);
  return undefined;
}

/** 内阁私下政治交易（契约 1.4）：14 天期承诺换当场倒戈支持，违约翻脸。 */
function cabinetDeal(s: State, personId: string, promise: string): string | undefined {
  const p = s.people.find((x) => x.id === personId);
  if (!p || !p.alive) return '找不到这位阁员';
  const cab = cabinetOf(s);
  const opt = cab.deal_options.find((o) => o.id === promise);
  if (!opt) return '没有这种交易';
  const open = cab.deals_active.filter((d) => !d.fulfilled);
  if (open.length >= DEAL_MAX_ACTIVE) return `最多同时背 ${DEAL_MAX_ACTIVE} 个没兑现的承诺`;
  if (open.some((d) => d.person === personId)) return '和这位阁员已经有一笔没兑现的承诺了';
  if (!spendHours(s, 1)) return '这一段剩余时间不足';

  cab.deals_active.push({
    id: `deal_${s.time.day}_${s.time.tick}_${cab.deals_active.length}`,
    person: personId,
    person_name: p.short || p.name,
    promise,
    promise_zh: opt.label,
    days_left: DEAL_DAYS,
    reward_zh: '未来 10 天内阁提案阻力 −12；兑现后信任上升',
    penalty_zh: '到期未兑现：信任 −15、怨气 +18、内阁团结 −5',
    fulfilled: false,
  });
  s.cabinet = cab;
  p.trust = bump(p.trust, 4);
  p.resentment = bump(p.resentment, -4);
  p.recent_note = `与我做了一笔交易：${opt.label}。`;

  // 性格共振（契约 1.6）：和喜欢的人交易减压，和讨厌的人交易憋火
  const feel = feelOf(p, s);
  if (feel.feel === 'favored') {
    s.mind.day_stress = Math.max(0, round1((s.mind.day_stress ?? 40) - 3));
    s.body.energy = bump01(s.body.energy, 0.03);
  } else if (feel.feel === 'disliked') {
    const doubled = isElevated(s.mind.episode);
    s.mind.day_stress = Math.min(100, round1((s.mind.day_stress ?? 40) + (doubled ? 8 : 5)));
    s.body.energy = bump01(s.body.energy, -0.03);
  }

  const flags = (s.flags ?? {}) as Record<string, unknown>;
  flags.deal_resist_days = 10;
  s.flags = flags;

  const line = `与${p.short || p.name}达成交易：${opt.label}（${DEAL_DAYS} 天内兑现）。`;
  s.toasts.push(line);
  if (feel.feel === 'disliked') s.toasts.push('和不对付的人做交易：陪笑憋火，压力上涨。');
  pushDiary(s, line);
  noteSummary(s, { kind: 'politics', text: line });
  return undefined;
}

/** 奇谋冷却与门槛写回桌面（mock 自己维护冷却天数）。 */
function syncGambits(s: State): void {
  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const cd = (flags.gambit_cd ?? {}) as Record<string, number>;
  const gate = gambitGateOpen(s.mind);
  const reason = gambitGateReason(s.mind);
  const desk = deskOf(s);
  desk.gambits = gambitsOf(s).map((g) => {
    const left = Math.max(0, Math.round(cd[g.id] ?? 0));
    return {
      ...g,
      cooldown_left: left,
      available: left <= 0 && gate,
      reason: left > 0 ? `还要冷却 ${left} 天` : (gate ? '' : reason),
    };
  });
  s.desk = desk;
}

/** 发动一项丘吉尔奇谋（契约 1.5）：高收益、高代价。 */
function launchGambit(s: State, id: string): string | undefined {
  const g = gambitsOf(s).find((x) => x.id === id);
  if (!g) return '没有这项奇谋';
  if (!g.available) return g.reason || '现在发动不了';
  if ((s.hours_left ?? 0) < g.hours) return `这一段只剩 ${s.hours_left ?? 0} 小时，要 ${g.hours} 小时`;
  if (s.headline.political_capital < g.capital) return `要 ${g.capital} 点政权资本，现在不够`;
  spendHours(s, g.hours);
  spendCapital(s, g.capital);

  const success = (hashOf(s.time.date, id, String(s.time.tick)) % 100) >= 28;
  const h = s.headline;
  const top = crisesOf(s)[0];
  if (success) {
    h.national_will = bump(h.national_will, 8);
    h.war_support = bump(h.war_support, 4);
    if (top) moveCrisis(s, top.id, 18);
    if (id === 'habakkuk_carrier') {
      s.war.naval.sinkings_week = Math.max(0, Math.round((s.war.naval.sinkings_week - 0.03) * 100) / 100);
      s.war.naval.escorts += 4;
    } else if (id === 'berlin_night_raid') {
      h.press = bump(h.press, 5);
    } else if (id === 'norway_raid') {
      s.war.air.air_superiority = bump01(s.war.air.air_superiority, 0.03);
    }
  } else {
    h.commons = bump(h.commons, -6);
    h.press = bump(h.press, -4);
    h.national_will = bump(h.national_will, -3);
    if (top) moveCrisis(s, top.id, -6);
  }

  // 代价：参谋长与第一海务大臣大怒，压力与睡眠债上涨
  for (const pid of ['alan_brooke', 'pound']) {
    const p = s.people.find((x) => x.id === pid);
    if (!p) continue;
    p.trust = bump(p.trust, -8);
    p.resentment = bump(p.resentment, 10);
    p.recent_note = `对「${g.title}」大发雷霆。`;
  }
  h.generals = bump(h.generals, -4);
  s.mind.day_stress = Math.min(100, round1((s.mind.day_stress ?? 40) + 6));
  s.mind.sleep_debt = round1(clamp(s.mind.sleep_debt + 1.2, 0, 12));
  s.mind.activation = bump01(s.mind.activation, 0.05);
  s.mind.hubris = bump01(s.mind.hubris ?? 0, 0.05);

  const flags = (s.flags ?? {}) as Record<string, unknown>;
  const cd = (flags.gambit_cd ?? {}) as Record<string, number>;
  cd[id] = g.cooldown_days;
  flags.gambit_cd = cd;
  s.flags = flags;
  syncGambits(s);

  const line = success
    ? `「${g.title}」赌赢了：${g.reward_note}。`
    : `「${g.title}」赌输了：下院与报界都在看笑话。`;
  s.toasts.push(line);
  s.toasts.push('布鲁克与庞德大怒：信任下降，睡眠债与压力都在涨。');
  pushDiary(s, `我发动了「${g.title}」。${line}`);
  noteSummary(s, { kind: 'war', text: `${line} 代价：参谋长与海军大怒，睡眠债 +1.2 小时。` });
  return undefined;
}

function actionReason(s: State, action: DeskAction, cooldown: number): string | undefined {
  if (cooldown > 0) return `还要冷却 ${cooldown} 天`;
  if (!action.available) return action.reason || '现在做不了';
  if ((s.hours_left ?? 0) < action.hours) return `这一段只剩 ${s.hours_left ?? 0} 小时，要 ${action.hours} 小时`;
  if (s.headline.political_capital < action.cost_cap) return `要 ${action.cost_cap} 点政权资本，现在不够`;
  return undefined;
}

function payDeskAction(s: State, action: DeskAction): void {
  spendHours(s, action.hours);
  spendCapital(s, action.cost_cap);
  s.body.energy = bump01(s.body.energy, -(action.energy_cost ?? 0) / 100);
}

function finishDeskAction(s: State, group: 'speech' | 'inspect' | 'spy', cooldown: number, toast: string, diary: string, summary: PhaseSummaryItem): void {
  const desk = deskOf(s);
  if (group === 'speech') desk.speech_cd = cooldown;
  if (group === 'inspect') desk.inspect_cd = cooldown;
  if (group === 'spy') desk.spy_cd = cooldown;
  s.desk = desk;
  s.toasts.push(toast);
  pushDiary(s, diary);
  noteSummary(s, summary);
  s.mind.play_effects = fallbackPlayEffects(s.mind);
}

function pmSpeech(s: State, tone: SpeechTone): string | undefined {
  const desk = deskOf(s);
  const action = desk.speeches.find((a) => a.id === tone);
  if (!action) return '没有这种演说基调';
  const reason = actionReason(s, action, desk.speech_cd);
  if (reason) return reason;
  payDeskAction(s, action);

  const boost = isElevated(s.mind.episode) ? 1.3 : 1;
  const h = s.headline;
  let effect = '';
  if (tone === 'defiant') {
    h.national_will = bump(h.national_will, 6 * boost);
    h.war_support = bump(h.war_support, 4 * boost);
    s.politics.cabinet_unity = bump(s.politics.cabinet_unity, 2 * boost);
    moveCrisis(s, 'cabinet_appeasers', 14 * boost);
    moveCrisis(s, 'dunkirk_window', 3 * boost);
    effect = '下院与内阁里的主和派都听见了';
  } else if (tone === 'warmth') {
    h.public = bump(h.public, 5 * boost);
    h.national_will = bump(h.national_will, 3 * boost);
    moveCrisis(s, 'cabinet_appeasers', 2 * boost);
    effect = '防空洞里的伦敦人稳住了心神';
  } else if (tone === 'america') {
    s.war.diplomacy.usa = bump(s.war.diplomacy.usa, 6 * boost);
    h.war_support = bump(h.war_support, 2 * boost);
    moveCrisis(s, 'cabinet_appeasers', 3 * boost);
    effect = '华盛顿开始认真听我们说话';
  } else {
    h.generals = bump(h.generals, 4 * boost);
    h.press = bump(h.press, 3 * boost);
    h.war_support = bump(h.war_support, 2 * boost);
    moveCrisis(s, 'dunkirk_window', 3 * boost);
    effect = '前线与报界都被这几句话点着了';
  }
  s.mind.activation = bump01(s.mind.activation, isElevated(s.mind.episode) ? 0.05 : 0.02);
  s.mind.sleep_debt = round1(clamp(s.mind.sleep_debt + (isElevated(s.mind.episode) ? 0.6 : 0.3), 0, 12));
  s.mind.hubris = bump01(s.mind.hubris ?? 0, isElevated(s.mind.episode) ? 0.04 : 0.015);
  finishDeskAction(s, 'speech', 7, `发表《${action.label}》：${effect}。`, `我发表了${action.label}。${effect}。`,
    { kind: 'politics', text: `${action.label}传遍全国：${effect}。` });
  return undefined;
}

function pmInspect(s: State, target: InspectTarget): string | undefined {
  const desk = deskOf(s);
  const action = desk.inspections.find((a) => a.id === target);
  if (!action) return '没有这个视察目标';
  const reason = actionReason(s, action, desk.inspect_cd);
  if (reason) return reason;
  payDeskAction(s, action);

  const h = s.headline;
  let effect = '';
  if (target === 'east_end') {
    h.public = bump(h.public, 5);
    h.national_will = bump(h.national_will, 4);
    effect = '东区的人看见首相钻进了瓦砾堆';
  } else if (target === 'fighter_cmd') {
    s.war.air.air_superiority = bump01(s.war.air.air_superiority, 0.05);
    const home = s.war.theaters.find((t) => t.id === 'home');
    if (home) home.morale = bump01(home.morale, 0.06);
    moveCrisis(s, 'dunkirk_window', 8);
    effect = '道丁与飞行员知道首相就在标图桌后';
  } else if (target === 'shipyard') {
    for (const id of ['merchant', 'escort']) {
      const line = s.war.production.find((p) => p.id === id);
      if (line) line.efficiency = bump01(line.efficiency, 0.04);
    }
    s.war.naval.tonnage = round1(s.war.naval.tonnage + 0.3);
    h.tonnage = s.war.naval.tonnage;
    moveCrisis(s, 'atlantic_lifeline', 10);
    effect = '船坞里的炉火与锤声都更密了';
  } else {
    const home = s.war.theaters.find((t) => t.id === 'home');
    if (home) {
      home.morale = bump01(home.morale, 0.07);
      home.readiness = bump01(home.readiness ?? 0.5, 0.05);
    }
    h.national_will = bump(h.national_will, 2);
    moveCrisis(s, 'dunkirk_window', 3);
    effect = '拿猎枪的本土防卫军也敢把腰杆挺直';
  }
  s.mind.allostatic = bump01(s.mind.allostatic, 0.01);
  finishDeskAction(s, 'inspect', 5, `完成${action.label}：${effect}。`, `我去了${action.label.replace(/^视察|^赴|^督查|^检阅/, '')}。${effect}。`,
    { kind: 'war', text: `${action.label}：${effect}。` });
  return undefined;
}

function spyOperation(s: State, op: SpyOp): string | undefined {
  const desk = deskOf(s);
  const action = desk.spy_ops.find((a) => a.id === op);
  if (!action) return '没有这项谍战行动';
  const reason = actionReason(s, action, desk.spy_cd);
  if (reason) return reason;
  const intel = s.intel;
  if (!intel) return '情报机构还没有建立';
  if (intel.available?.spy === false) return intel.reasons?.spy || '现在不是时候';
  payDeskAction(s, action);

  // 泄露风险只走档位：低 / 中 / 高 / 极高
  const leak: number = intel.ultra_leak_band ?? 1;
  let nextLeak = leak;
  let effect = '';
  let markTheater = '';
  if (op === 'decoy_convoy') {
    s.war.naval.sinkings_week = Math.max(0, round1(s.war.naval.sinkings_week - 0.03));
    for (const convoy of s.war.naval.convoys) convoy.threat = bump01(convoy.threat, -0.15);
    nextLeak = Math.random() < 0.5 ? leak + 1 : leak;
    moveCrisis(s, 'atlantic_lifeline', 10);
    markTheater = 'atlantic';
    effect = '狼群被假船期引向了空海域';
  } else if (op === 'fake_landing') {
    for (const front of s.war.fronts) if (front.active && front.attacker !== 'GBR') front.progress = bump01(front.progress, -0.05);
    nextLeak = leak + 1;
    moveCrisis(s, 'dunkirk_window', 8);
    markTheater = 'france';
    effect = '德军装甲师被假军团钉在了别处';
  } else if (op === 'double_cross') {
    intel.double_agents += 1;
    nextLeak = Math.random() < 0.35 ? leak + 1 : leak;
    moveCrisis(s, 'cabinet_appeasers', 3);
    effect = 'XX 委员会多了一名替我们说话的德国间谍';
  } else {
    nextLeak = leak - 1;
    for (const front of s.war.fronts) if (front.active && front.attacker !== 'GBR') front.progress = bump01(front.progress, 0.02);
    moveCrisis(s, 'dunkirk_window', -3);
    moveCrisis(s, 'atlantic_lifeline', -2);
    markTheater = 'france';
    effect = '布莱切利园保住了眼睛，前线却得暂时摸黑';
  }
  const band = Math.max(0, Math.min(3, nextLeak)) as LeakBand;
  intel.ultra_leak_band = band;
  if (band >= 3) {
    intel.ultra_enabled = false;
    intel.ultra_down_days = 30;
    intel.double_agents_lost += 1;
    s.toasts.push('Ultra 泄露：恩尼格玛换转子，布莱切利园要瞎 30 天。');
  }
  intel.hubris_warn = (s.mind.hubris ?? 0) >= 0.45;
  // 行动挂进「进行中的行动」，受影响的战区挂进「情报正在影响」：谍战要看得见
  intel.ops = [...(intel.ops ?? []).filter((o) => o.id !== op), { id: op, label: action.label, note: effect, days_left: 5 }];
  const theater = markTheater ? s.war.theaters.find((t) => t.id === markTheater) : undefined;
  if (theater) {
    intel.marks = [
      ...(intel.marks ?? []).filter((m) => m.theater_id !== theater.id),
      { theater_id: theater.id, theater_name: theater.name, note: `${action.label}：${effect}`, days_left: 5 },
    ];
  }
  finishDeskAction(s, 'spy', 6, `${action.label}：${effect}。`, `我批准了${action.label}。${effect}。`,
    { kind: 'intel', text: `${action.label}：${effect}。Ultra 泄露风险${LEAK_BAND_ZH[band]}。` });
  return undefined;
}

/** mock 自己按当前时段重算情报操作的可用性：不在窗口里就写明「现在不是时候」。 */
function syncIntelGates(s: State): void {
  const it = s.intel;
  if (!it) return;
  it.windows ??= {};
  it.available ??= {};
  it.reasons ??= {};
  const label: Record<IntelActionKey, string> = {
    verify: '核实', act: '采信并下训令', doubt: '压下', fund: '追加经费', spy: '谍战行动', ultra: '开关 Ultra',
  };
  for (const key of Object.keys(label) as IntelActionKey[]) {
    const window = it.windows[key];
    const open = windowOpen(window, s.time.phase);
    it.available[key] = open;
    it.reasons[key] = open ? '' : windowReason(label[key], window);
  }
}

/** mock 自己按当前时段重算人物动作：冷却优先，不在窗口里写明「现在不是时候」。 */
function syncPersonActions(s: State): void {
  for (const p of s.people) {
    if (!p.actions) continue;
    p.actions = p.actions.map((a) => {
      const cooling = (a.cooldown_left ?? 0) > 0;
      const inWindow = windowOpen(a.window, s.time.phase);
      const reason = cooling ? `还要等 ${a.cooldown_left} 天` : !inWindow ? windowReason(a.label, a.window) : '';
      return {
        ...a,
        available: !reason,
        reason,
        ...(isInvite(a) ? { odds: deriveInviteOdds(p) } : {}),
      };
    });
  }
}

/** mock 自己按当前时段重算带窗口的动作：桌面筹码 / 内阁行动 / 外交 / 国策 / 竞选。 */
function syncWindowGates(s: State): void {
  const phase = s.time.phase;
  const gate = <T extends { window?: string; available?: boolean; reason?: string }>(a: T, label: string): T => {
    if (!a.window) return a;
    const open = windowOpen(a.window, phase);
    return { ...a, available: open, reason: open ? '' : windowReason(label, a.window) };
  };
  const desk = deskOf(s);
  s.desk = {
    ...desk,
    speeches: desk.speeches.map((a) => gate(a, a.label)),
    inspections: desk.inspections.map((a) => gate(a, a.label)),
    spy_ops: desk.spy_ops.map((a) => gate(a, a.label)),
  };
  if (s.politics.cabinet_actions) {
    s.politics.cabinet_actions = s.politics.cabinet_actions.map((a) => {
      if ((a.cooldown_left ?? 0) > 0) return { ...a, available: false, reason: `还要等 ${a.cooldown_left} 天` };
      return gate(a, a.name);
    });
  }
  if (s.diplo_actions) {
    s.diplo_actions = s.diplo_actions.map((a) => {
      if (a.locked) return { ...a, available: false, reason: a.reason || '条件还不成熟' };
      if (a.cooldown > 0) return { ...a, available: false, reason: `还要等 ${a.cooldown} 天` };
      return gate(a, a.name);
    });
  }
  if (s.focuses) {
    s.focuses = s.focuses.map((f) => (f.state === 1 ? gate(f, f.name) : f));
  }
  const c = s.campaign;
  if (c) {
    c.windows ??= {};
    c.available ??= {};
    c.reasons ??= {};
    const label: Record<CampaignKind, string> = { broadcast: '竞选广播', tour: '走访选区', silence: '今天不说话' };
    for (const kind of Object.keys(label) as CampaignKind[]) {
      const window = c.windows[kind];
      const open = windowOpen(window, phase) && !c.acted_today;
      c.available[kind] = open;
      c.reasons[kind] = open ? '' : c.acted_today ? '今天已经跑过一场' : windowReason(label[kind], window);
    }
    c.gaffe_band = gaffeBandFromHubris(c.hubris ?? 0);
  }
}

/** 采信 / 核实 / 压下一份情报评估。 */
function intelDecide(s: State, id: string, action: 'act' | 'doubt' | 'verify'): string | undefined {
  const it = s.intel;
  if (!it) return '情报机构还没有建立';
  const a = it.assessments.find((x) => x.id === id);
  if (!a) return '没有这份情报评估';
  if (a.state !== 'pending' && a.state !== 'verified') return '这份评估已经处理过了';
  const gate = it.available?.[action];
  if (gate === false) return it.reasons?.[action] || '现在不是时候';
  const hours = action === 'verify' ? 2 : 1;
  if (action === 'verify' && s.headline.political_capital < 2) return '核实要 2 点政权资本';
  if (!spendHours(s, hours)) return `这一段剩余时间不足，至少需要 ${hours} 小时`;
  if (action === 'verify') spendCapital(s, 2);
  if (action === 'act') {
    a.state = 'acted';
    a.verdict = '已按这份情报下了训令。';
    it.correct_acted += 1;
    // 采信的情报开始影响它所指的战区
    const theater = s.war.theaters.find((t) => a.topic.includes(t.name));
    if (theater) {
      it.marks = [...(it.marks ?? []).filter((m) => m.theater_id !== theater.id), {
        theater_id: theater.id, theater_name: theater.name, note: `采信「${a.question}」后下了训令`, days_left: 4,
      }];
    }
  } else if (action === 'verify') {
    a.state = 'verified';
    a.confidence_band = Math.min(2, (a.confidence_band ?? 1) + 1) as Band;
    a.verdict = '核实过了：来源对得上。';
  } else {
    a.state = 'doubted';
    a.verdict = '先压下，等别的来源印证。';
  }
  s.toasts.push(`${a.question}：${a.verdict}`);
  noteSummary(s, { kind: 'intel', text: `${a.question}：${a.verdict}` });
  return undefined;
}

/** 开关 Ultra。 */
function intelUltra(s: State, on: boolean): string | undefined {
  const it = s.intel;
  if (!it) return '情报机构还没有建立';
  if (it.available?.ultra === false) return it.reasons?.ultra || '现在不是时候';
  if (it.ultra_down_days > 0) return `布莱切利园还要瞎 ${it.ultra_down_days} 天`;
  if (!spendHours(s, 1)) return '这一段剩余时间不足，至少需要 1 小时';
  it.ultra_enabled = on;
  s.toasts.push(on ? 'Ultra 重新启用：情报更准，泄露风险也会涨。' : 'Ultra 已停用。');
  return undefined;
}

/** 追加情报经费：来源与特别行动处各升一档（0..5）。 */
function intelFund(s: State, target: string): string | undefined {
  const it = s.intel;
  if (!it) return '情报机构还没有建立';
  if (it.available?.fund === false) return it.reasons?.fund || '现在不是时候';
  if (s.headline.political_capital < 3) return '追加经费要 3 点政权资本';
  if (!spendHours(s, 1)) return '这一段剩余时间不足，至少需要 1 小时';
  spendCapital(s, 3);
  if (target === 'soe') {
    it.soe_steps = Math.min(5, (it.soe_steps ?? 2) + 1);
    s.toasts.push('特别行动处的经费宽裕了一档：敌占区的破坏会更频繁。');
  } else {
    const src = it.sources.find((x) => x.id === target);
    if (!src) return '没有这个情报来源';
    src.funding_steps = Math.min(5, (src.funding_steps ?? 2) + 1);
    s.toasts.push(`${src.name}的经费宽裕了一档。`);
  }
  return undefined;
}

/** 竞选：广播 / 走访 / 不说话。 */
function campaignAction(s: State, kind: CampaignKind): string | undefined {
  const c = s.campaign;
  if (!c || !c.active) return '现在不是竞选期';
  if (c.available?.[kind] === false) return c.reasons?.[kind] || '现在不是时候';
  const cost = kind === 'broadcast' ? 3 : kind === 'tour' ? 2 : 0;
  const hours = kind === 'broadcast' ? 2 : kind === 'tour' ? 3 : 1;
  if (s.headline.political_capital < cost) return `要 ${cost} 点政权资本`;
  if (!spendHours(s, hours)) return `这一段剩余时间不足，至少需要 ${hours} 小时`;
  spendCapital(s, cost);
  c.acted_today = true;
  if (kind === 'broadcast') {
    const gaffe = gaffeBandFromHubris(c.hubris ?? 0);
    if (Math.random() < (gaffe === 2 ? 0.4 : gaffe === 1 ? 0.2 : 0.08)) {
      c.support = round1(Math.max(0, c.support - 1.5));
      s.politics.press = bump(s.politics.press, -3);
      s.toasts.push('广播里说错了话：报界抓住不放。');
    } else {
      c.support = round1(Math.min(80, c.support + 2.4));
      s.toasts.push('竞选广播反响不错。');
    }
  } else if (kind === 'tour') {
    c.support = round1(Math.min(80, c.support + 1.6));
    s.toasts.push('走访了几个选区：稳，没说错话。');
  } else {
    c.hubris = bump01(c.hubris ?? 0, -0.05);
    s.toasts.push('今天没开口：自大降了一点。');
  }
  return undefined;
}

/** 旧存档 / 旧后端缺字段时补齐 V2 外壳；界面与 reducer 都不会因缺字段而崩。 */
function ensureV2(s: State): void {
  s.crises = Array.isArray(s.crises) ? crisesOf(s) : [];
  s.desk = s.desk ? deskOf(s) : defaultDesk();
  if (!Array.isArray(s.mind.play_effects) || !s.mind.play_effects.length) s.mind.play_effects = fallbackPlayEffects(s.mind);
  s.mind.meds.therapy_count = Math.max(0, Math.round(s.mind.meds.therapy_count ?? s.mind.meds.therapy * 5));
  s.mind.meds.rest_count = Math.max(0, Math.round(s.mind.meds.rest_count ?? 0));
  s.mind.treatment_cooldowns ??= { rest: 0, therapy: 0, insulin: 0, ect: 0 };
  s.mind.treatments = fallbackTreatments(s);
  // V4：红签 / 战报 / 生死簿 / 调防 / 交易 / 奇谋 / 性格共振
  normalizeV4State(s);
  syncGambits(s);
  syncIntelGates(s);
  syncPersonActions(s);
  syncWindowGates(s);
}

function finishTreatment(s: State, id: TreatmentId, note: string): void {
  const def = TREATMENT_STATIC[id];
  s.mind.treatment_cooldowns ??= {};
  s.mind.treatment_cooldowns[id] = def.cooldownDays;
  s.toasts.push(`${def.label}：${note}。`);
  pushDiary(s, `莫兰安排了一次${def.label}。${note}。`);
  noteSummary(s, { kind: 'mind', text: `${def.label}完成：${note}。` });
  s.mind.play_effects = fallbackPlayEffects(s.mind);
}

/** 莫兰诊室：医学门槛、耗时、冷却与整数次数都按契约校验。 */
function doctor(s: State, id: TreatmentId): string | undefined {
  const reason = treatmentReason(s, id);
  if (reason) return reason;
  const def = TREATMENT_STATIC[id];
  const m = s.mind;
  const hours = def.allPhaseHours ? Math.max(0, s.hours_left ?? 0) : def.minHours;
  if (!spendHours(s, hours)) return `这一段剩余时间不足，至少需要 ${def.minHours} 小时`;

  if (id === 'rest') {
    m.meds.rest_count = Math.max(0, Math.round(m.meds.rest_count ?? 0)) + 1;
    s.body.energy = bump01(s.body.energy, 0.18);
    s.body.health = bump01(s.body.health, 0.02);
    m.sleep_debt = round1(clamp(m.sleep_debt - 1.2, 0, 12));
    m.allostatic = bump01(m.allostatic, -0.04);
    finishTreatment(s, id, `卧床一小时，精力回升，睡眠债降到 ${m.sleep_debt.toFixed(1)} 小时`);
  } else if (id === 'therapy') {
    m.meds.therapy_count = Math.max(0, Math.round(m.meds.therapy_count ?? m.meds.therapy * 5)) + 1;
    m.meds.therapy = bump01(m.meds.therapy, 0.2);
    m.valence = Math.round(clamp(m.valence + 0.08, -1, 1) * 100) / 100;
    m.allostatic = bump01(m.allostatic, -0.06);
    if (m.warning_signs.length) m.warning_signs = m.warning_signs.slice(1);
    finishTreatment(s, id, `谈了两小时，异态负荷缓和；累计 ${m.meds.therapy_count} 次`);
  } else if (id === 'insulin') {
    m.meds.insulin = Math.max(0, Math.round(m.meds.insulin)) + 1;
    s.body.health = bump01(s.body.health, -0.08);
    spendCapital(s, 2);
    m.severity = bump01(m.severity, -0.2);
    m.valence = Math.round(clamp(m.valence + 0.18, -1, 1) * 100) / 100;
    m.episode_days = Math.max(0, m.episode_days - 3);
    finishTreatment(s, id, '本段全部时间用于治疗，发作被缩短，健康与政权资本有所损耗');
  } else {
    m.meds.ect = Math.max(0, Math.round(m.meds.ect)) + 1;
    m.cognition = bump01(m.cognition, -0.08);
    s.body.health = bump01(s.body.health, -0.03);
    spendCapital(s, 3);
    m.severity = bump01(m.severity, -0.35);
    m.valence = Math.round(clamp(m.valence + 0.22, -1, 1) * 100) / 100;
    m.episode_days = Math.max(0, m.episode_days - 5);
    finishTreatment(s, id, '本段全部时间用于治疗，重度发作被打断，短期记忆与政治声望受损');
  }
  if ((id === 'insulin' || id === 'ect') && m.severity <= 0.12) {
    m.episode = 'recovery';
    m.episode_zh = '恢复';
    m.episode_days = 0;
    m.psychosis = false;
    m.mixed = false;
  }
  return undefined;
}

function setMed(s: State, drug: 'barbiturate' | 'amphetamine', dose: number): string | undefined {
  if (!Number.isInteger(dose) || dose < 0 || dose > 2) return '没有这种剂量';
  if (s.game.safe_mode && dose > 0) return '安全模式已禁用成瘾性用药';
  const m = s.mind;
  m.meds[drug] = dose;
  if (drug === 'barbiturate') {
    m.sleep_debt = round1(clamp(m.sleep_debt - 0.4 * dose, 0, 12));
    m.cognition = bump01(m.cognition, -0.03 * dose);
    m.activation = bump01(m.activation, -0.03 * dose);
  } else {
    m.valence = Math.round(clamp(m.valence + 0.05 * dose, -1, 1) * 100) / 100;
    m.activation = bump01(m.activation, 0.06 * dose);
    m.sleep_debt = round1(clamp(m.sleep_debt + 0.4 * dose, 0, 12));
    m.impulsivity = bump01(m.impulsivity, 0.03 * dose);
  }
  const name = drug === 'barbiturate' ? '巴比妥' : '苯丙胺';
  s.toasts.push(`${name}剂量已改为${dose === 0 ? '停用' : dose === 1 ? '小剂量' : '大剂量'}。`);
  s.mind.play_effects = fallbackPlayEffects(s.mind);
  return undefined;
}

/** 个人应对：每天一次，每次固定消耗 1 小时。 */
function coping(s: State, kind: string): string | undefined {
  if (s.mind.coping_used) return '今天已经用过一次个人应对';
  if (s.game.safe_mode && kind === 'drink') return '安全模式已禁用饮酒';
  if ((s.hours_left ?? 0) < 1) return '这一段剩余时间不足，先推进到下一段';
  const allowed = new Set(['paint', 'walk', 'letter', 'talk', 'drink', 'cold', 'nap', 'work']);
  if (!allowed.has(kind)) return '没有这种应对方式';
  spendHours(s, 1);
  s.mind.coping_used = true;
  const m = s.mind;
  let note = '';
  if (kind === 'paint') { m.valence = Math.round(clamp(m.valence + 0.05, -1, 1) * 100) / 100; m.allostatic = bump01(m.allostatic, -0.03); note = '画了一个小时，心绪慢了下来'; }
  else if (kind === 'walk') { s.body.energy = bump01(s.body.energy, 0.04); m.allostatic = bump01(m.allostatic, -0.04); note = '散步一小时，肩上的劲松了一些'; }
  else if (kind === 'letter') { m.meaning_sources.family = bump01(m.meaning_sources.family, 0.03); m.valence = Math.round(clamp(m.valence + 0.03, -1, 1) * 100) / 100; note = '写了一封家书，家庭这一头更有分量'; }
  else if (kind === 'talk') { m.allostatic = bump01(m.allostatic, -0.06); m.valence = Math.round(clamp(m.valence + 0.03, -1, 1) * 100) / 100; note = '找人谈了一个小时，心里的话有了出口'; }
  else if (kind === 'drink') { s.body.alcohol = bump01(s.body.alcohol, 0.08); m.sleep_debt = round1(clamp(m.sleep_debt - 0.3, 0, 12)); m.cognition = bump01(m.cognition, -0.02); note = '喝了一杯，困意来了，代价记在肝脏上'; }
  else if (kind === 'cold') { m.activation = bump01(m.activation, -0.05); s.body.energy = bump01(s.body.energy, 0.02); note = '冲了个冷水浴，躁动压下去一点'; }
  else if (kind === 'nap') { s.body.energy = bump01(s.body.energy, 0.08); m.sleep_debt = round1(clamp(m.sleep_debt - 0.5, 0, 12)); note = '小睡一小时，精力补回来一些'; }
  else { s.headline.political_capital = bump(s.headline.political_capital, 1); m.allostatic = bump01(m.allostatic, 0.03); note = '埋首工作一小时，公事推进，异态负荷略增'; }
  s.toasts.push(`${note}。`);
  pushDiary(s, `${note}。`);
  noteSummary(s, { kind: 'mind', text: `${note}。` });
  s.mind.play_effects = fallbackPlayEffects(s.mind);
  return undefined;
}

/** 提案预览（契约 2.2）：推动力 / 阻力 / 资本 / 落地天数。 */
export function mockProposalPreview(s: State, kind: string, payload: string): ProposalPreview | null {
  const m = /line=([^;]+);factories=(-?\d+(?:\.\d+)?)/.exec(payload);
  if (kind !== 'production' || !m) return null;
  const line = s.war.production.find((p) => p.id === m[1]);
  if (!line) return null;
  const target = Number(m[2]);
  const delta = target - line.factories;
  const hash = line.id.split('').reduce((n, c) => n + c.charCodeAt(0), 0);
  const push = Math.round(clamp(38 + (hash % 17) + delta * 4 + s.headline.political_capital * 0.18, 5, 95));
  // 私下交易生效期间：内阁提案阻力 −12（契约 1.4）
  const dealDays = Number(((s.flags ?? {}) as Record<string, unknown>).deal_resist_days ?? 0);
  const resist = Math.round(clamp(30 + (hash % 13) - delta * 2 - (dealDays > 0 ? 12 : 0), 5, 90));
  const cost = Math.max(1, Math.round(2 + Math.abs(delta) * 0.5));
  const accepted = push >= resist;
  const sponsor = delta >= 0 ? '比弗布鲁克' : '安德森';
  return {
    ok: true, kind: 'production', title: `${line.name}：${line.factories} → ${target} 座`,
    cost, base_cost: cost, push, resist, authority: push - resist, lead_days: Math.max(3, 5 + Math.abs(delta) * 2),
    accepted, why: accepted ? '' : '主管阁员不同意，党内后排也不肯背书',
    slots: s.proposal_slots ?? 3, in_flight: (s.proposals ?? []).filter((p) => p.open).length,
    queue_full: false, can_afford: s.headline.political_capital >= cost,
    sponsor: delta >= 0 ? 'beaverbrook' : 'anderson', sponsor_post: '生产委员会', sponsor_name: sponsor,
  };
}

export function reduceMock(s: State, cmd: Command): { ok: boolean; error?: string; rev: number } {
  let error: string | undefined;
  ensureV2(s);
  switch (cmd.cmd) {
    case 'advance':
      error = advance(s);
      break;
    case 'pause':
      s.time.paused = true;
      break;
    case 'resume':
      s.time.paused = false;
      break;
    case 'speed':
      s.time.speed = clamp(Math.round(cmd.value), 1, 3);
      break;
    case 'choose':
      error = choose(s, cmd.scene, cmd.option);
      break;
    case 'skip_scene':
      if (s.scene && s.scene.can_skip) s.scene = null;
      else error = '该场景不可跳过';
      break;
    case 'mark_read': {
      const b = s.box.find((x) => x.id === cmd.box);
      if (b) b.read = true;
      break;
    }
    case 'open_box':
      error = openBox(s, cmd.box);
      break;
    case 'decide_box': {
      error = decideBox(s, cmd.box, cmd.option, cmd.style ?? 'normal', cmd.action_slip === true);
      break;
    }
    case 'use_action_slip':
      error = useActionSlip(s, cmd.target_kind, cmd.target_id);
      break;
    case 'set_posture':
      error = setPosture(s, cmd.theater, cmd.posture);
      break;
    case 'battle_intervene':
      error = battleIntervene(s, cmd.battle_id, cmd.theater_id, cmd.action);
      break;
    case 'redeploy':
      error = redeploy(s, cmd.asset, cmd.from_theater, cmd.to_theater, cmd.amount);
      break;
    case 'cabinet_deal':
      error = cabinetDeal(s, cmd.person, cmd.promise);
      break;
    case 'launch_gambit':
      error = launchGambit(s, cmd.id);
      break;
    case 'pm_speech':
      error = pmSpeech(s, cmd.tone);
      break;
    case 'pm_inspect':
      error = pmInspect(s, cmd.target);
      break;
    case 'spy_op':
      error = spyOperation(s, cmd.op);
      break;
    case 'person_action':
      error = personAction(s, cmd.person, cmd.action);
      break;
    case 'pet_interact':
      error = petInteract(s, cmd.pet);
      break;
    case 'set_schedule':
      s.schedule.blocks = cmd.blocks.map((b) => ({ ...b }));
      applySchedule(s);
      s.toasts.push('作息已调整。');
      break;
    case 'set_med':
      error = setMed(s, cmd.drug, cmd.dose);
      break;
    case 'doctor':
      error = doctor(s, cmd.action);
      break;
    case 'coping':
      error = coping(s, cmd.kind);
      break;
    case 'intel_decide':
      error = intelDecide(s, cmd.id, cmd.action);
      break;
    case 'intel_ultra':
      error = intelUltra(s, cmd.on);
      break;
    case 'intel_fund':
      error = intelFund(s, cmd.target);
      break;
    case 'campaign':
      error = campaignAction(s, cmd.kind);
      break;
    case 'set_config':
      if (cmd.key in s.game) (s.game as unknown as Record<string, unknown>)[cmd.key] = cmd.value;
      break;
    case 'save':
    case 'load':
    case 'delete_save':
    case 'rename_save':
    case 'proposal_preview':
      // 由 api.save / api.load / api.previewProposal 处理
      break;
    case 'debug':
      // 调试：临时打开竞选期，方便在 mock 里看窗口、可用性与说错话的风险档
      if (cmd.action === 'start_campaign' && s.campaign) {
        s.campaign.active = true;
        s.campaign.days_left = 21;
        s.campaign.acted_today = false;
      }
      break;
    default:
      console.info('[mock] 未实现的命令：', cmd.cmd);
  }
  s.mind.treatments = fallbackTreatments(s);
  s.rev += 1;
  return { ok: !error, error, rev: s.rev };
}

// ---- mock 存档（localStorage） ----
interface SaveMeta { label?: string; note?: string; saved_at?: string; room?: string }

function readMeta(slot: string): SaveMeta {
  try {
    const raw = localStorage.getItem(META_PREFIX + slot);
    return raw ? (JSON.parse(raw) as SaveMeta) : {};
  } catch {
    return {};
  }
}

function writeMeta(slot: string, meta: SaveMeta): void {
  try {
    localStorage.setItem(META_PREFIX + slot, JSON.stringify(meta));
  } catch (err) {
    console.warn('[mock] 存档备注写入失败：', err);
  }
}

function nowStamp(): string {
  const d = new Date();
  const p = (n: number): string => String(n).padStart(2, '0');
  return `${d.getFullYear()}-${p(d.getMonth() + 1)}-${p(d.getDate())} ${p(d.getHours())}:${p(d.getMinutes())}:${p(d.getSeconds())}`;
}

export function saveMockSlot(slot: string, s: State, label?: string, note?: string, room?: string): void {
  try {
    localStorage.setItem(SAVE_PREFIX + slot, JSON.stringify(s));
    writeMeta(slot, { label, note, room, saved_at: nowStamp() });
  } catch (err) {
    console.warn('[mock] 存档失败：', err);
  }
}

export function loadMockSlot(slot: string): State | null {
  try {
    const raw = localStorage.getItem(SAVE_PREFIX + slot);
    if (!raw) return null;
    const s = JSON.parse(raw) as State;
    return s && s.time ? s : null;
  } catch {
    return null;
  }
}

export function deleteMockSlot(slot: string): void {
  try {
    localStorage.removeItem(SAVE_PREFIX + slot);
    localStorage.removeItem(META_PREFIX + slot);
  } catch (err) {
    console.warn('[mock] 删除存档失败：', err);
  }
}

export function renameMockSlot(slot: string, label?: string, note?: string): void {
  const meta = readMeta(slot);
  writeMeta(slot, { ...meta, label: label ?? meta.label, note: note ?? meta.note });
}

/** 全部 14 个槽位：空槽也要返回，界面上要画成空格。 */
export function listMockSlots(): SaveSlot[] {
  return SLOTS.map((slot) => {
    const s = loadMockSlot(slot);
    if (!s) return { slot, empty: true };
    const meta = readMeta(slot);
    return {
      slot,
      empty: false,
      label: meta.label || defaultLabel(s),
      note: meta.note ?? '',
      saved_at: meta.saved_at ?? '',
      date: s.time.date,
      phase: s.time.phase,
      day_num: s.time.day,
      headline: Math.round(s.headline.national_will),
      effort: s.effort ?? 0.6,
      episode: s.mind.episode,
      pending_box: s.box.filter((b) => b.requires_decision && !b.read).length,
      political_capital: Math.round(s.headline.political_capital),
      room: meta.room ?? 'map',
    };
  });
}

function defaultLabel(s: State): string {
  const d = parseDate(s.time.date);
  return `${d.year}年${d.month}月${d.day}日 · ${PHASE_CLOCK[s.time.phase]?.label ?? ''}`;
}
