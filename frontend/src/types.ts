// 状态契约 —— 与 docs/03_技术架构与接口契约.md §5 一一对应。前端只依赖这个文件。
export type Phase = 'morning' | 'day' | 'evening' | 'night';
/** 三档（低 / 中 / 高）：情报可信度、来源可靠度与信任、竞选说错话的风险都只给档位，不给精确数字。 */
export type Band = 0 | 1 | 2;
/** 密码破译泄露风险的四档：低 / 中 / 高 / 极高。 */
export type LeakBand = 0 | 1 | 2 | 3;
/** 邀约会不会被接受（人物互动）。 */
export type InviteOdds = '十拿九稳' | '多半会来' | '没把握' | '多半碰壁';
/** 课题成功的把握。 */
export type ResearchBand = '十拿九稳' | '多半能成' | '五五开' | '没把握';
/** 情报面板上受时段限制的六种操作。 */
export type IntelActionKey = 'verify' | 'act' | 'doubt' | 'fund' | 'spy' | 'ultra';
/** 竞选的三种动作。 */
export type CampaignKind = 'broadcast' | 'tour' | 'silence';
/** 时段窗口表：键 → 「晨·昼」这样的窗口串（「随时」= 不限）。 */
export type WindowMap<K extends string> = Partial<Record<K, string>>;
export type FlagMap<K extends string> = Partial<Record<K, boolean>>;
export type ReasonMap<K extends string> = Partial<Record<K, string>>;
export type Episode =
  | 'euthymia' | 'prodrome_mania' | 'prodrome_depression'
  | 'hypomania' | 'mania' | 'depression' | 'mixed' | 'recovery' | 'psychotic';
export type Posture = 'defend' | 'counter' | 'attack' | 'all_out' | 'hold' | 'retreat';
/** 契约 24：战区姿态收束为 4 档；旧存档里的 counter / all_out 由后端兼容映射成 attack。 */
export type PostureId = 'defend' | 'hold' | 'attack' | 'retreat';
export type Tone = 'normal' | 'manic' | 'depressive' | 'mixed';
export type SceneKind = 'setpiece' | 'decision' | 'daily' | 'letter' | 'speech' | 'dream' | 'press';
export type SceneLevel = 'A' | 'B' | 'C';
export type BoxKind =
  | 'cable' | 'memo' | 'press' | 'letter' | 'report' | 'bulletin'
  | 'family' | 'doctor' | 'intel' | 'war' | 'politics' | 'military';

export interface GameInfo { version: string; lang: string; safe_mode: boolean; auto_daily: boolean; reduce_motion: boolean; prologue?: boolean; difficulty?: 'standard' | 'hard'; }
export interface TimeInfo { tick: number; date: string; time: string; weekday: string; day: number; phase: Phase; paused: boolean; speed: number; }
export interface Headline {
  national_will: number; political_capital: number; war_support: number;
  cabinet_unity: number; commons: number; press: number; public: number; crown: number; generals: number;
  tonnage: number; ic: number; manpower: number;
}
export interface WarningSign { id: string; zh: string; }
/** 衰减修正：一次性加减，按天线性回收（借鉴 Vic3 的 decaying modifier） */
export interface Modifier { key: string; source: string; value: number; total: number; days_left: number; days_total: number; }
export interface ChartPoint { d: string; v: number; a: number; ep: Episode; }
export interface Meds {
  barbiturate: number; amphetamine: number; ect: number; insulin: number; therapy: number;
  /** 治疗累计次数（整数）；旧后端缺失时由前端兜底。 */
  therapy_count?: number;
  rest_count?: number;
}
export type TreatmentId = 'rest' | 'therapy' | 'insulin' | 'ect';
/** 莫兰诊室治疗项：后端已计算医学门槛、耗时与当前冷却。 */
export interface TreatmentDef {
  id: TreatmentId;
  label: string;
  /** 本次实际耗时；all_phase_hours 为真时代表消耗本段全部剩余小时。 */
  hours: number;
  all_phase_hours: boolean;
  /** 当前还需冷却几天（0 = 已冷却）。 */
  cooldown_days: number;
  count: number;
  available: boolean;
  reason: string;
  effect_note: string;
  /** 只能在这些时段安排（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
  /** 前端兜底可补的静态信息。 */
  min_hours?: number;
  cooldown_total_days?: number;
  /** 医学门槛的完整说明，供诊室卡片展示。 */
  medical_gate?: string;
}
export interface MeaningSources { destiny: number; duty: number; family: number; civilization: number; art: number; friendship: number; }
export interface Mind {
  valence: number; activation: number;
  episode: Episode; episode_zh: string; episode_days: number; severity: number; prodrome: number;
  sleep_debt: number; regularity: number; allostatic: number; kindling: number; cognition: number;
  /** 后端若提供今日压力（0–100）则直接使用；否则前端按异态负荷、睡眠债与精力兜底。 */
  day_stress?: number;
  willpower: number; meaning: number; insight: number; impulsivity: number;
  rapid_cycling: boolean; psychosis: boolean; mixed: boolean;
  slots: number; slots_max: number; reactivity: number; anhedonia: number; grandiosity: number;
  hubris?: number;
  warning_signs: WarningSign[];
  meaning_sources: MeaningSources;
  meds: Meds;
  /** 后端治疗项；旧快照缺失时由前端按同一医学门槛兜底。 */
  treatments?: TreatmentDef[];
  /** mock 模式使用的剩余冷却天数。 */
  treatment_cooldowns?: Partial<Record<TreatmentId, number>>;
  /** 双相心境带来的真实玩法加成与盲区代价（契约 2.4；后端没给时前端按相位兜底） */
  play_effects?: PlayEffect[];
  coping_used?: boolean;
  chart: ChartPoint[];
}
export interface LastSleep { hours: number; quality: number; bedtime: string; wake: string; }
export interface Body { health: number; energy: number; alcohol: number; tobacco: number; heart: number; liver: number; last_sleep: LastSleep; }
export interface ScheduleBlock { start: number; end: number; activity: string; }
export interface ActivityDef { id: string; zh: string; dur: number; }
export interface Schedule { blocks: ScheduleBlock[]; regularity: number; sleep_need: number; activities: ActivityDef[]; }
/** 人物互动动作（后端 person.actions）：共进晚餐 / 亲笔写信 / 召见私谈 …… */
export interface PersonAction {
  id: string; label: string; hint: string;
  /** 要花的小时数 */
  hours: number;
  /** 要花的政治资本 */
  cost_cap: number;
  /** 冷却还剩几天（0 = 可用） */
  cooldown_left: number;
  available: boolean;
  /** 不可用时的原因（后端可选；现在也包含「不是时候」） */
  reason?: string;
  /** 只能在这些时段做（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
  /** 这是一项邀约：对方可以婉拒。 */
  invite?: boolean;
  /** 邀约被接受的大致把握（只在 invite 为真时有意义）。 */
  odds?: InviteOdds | string;
}
export interface Person {
  id: string; name: string; short: string; role: string; route: boolean;
  trust: number; respect: number; intimacy: number; resentment: number; stage: number;
  mood: string; where: string; /** 地点中文名（后端可选字段；缺失时回退到 where） */ where_zh?: string; portrait: string; alive: boolean; bio: string; traits?: string[];
  /** 最近一条动态（后端新字段）：今早捎来的短笺、昨晚的争执…… */
  recent_note?: string;
  /** 是否家人（后端新字段；缺失时前端按 role / id 推断） */
  is_family?: boolean;
  /** 可发起的互动（后端新字段；缺失时前端按家人 / 人物线给默认动作） */
  actions?: PersonAction[];
  /** 丘吉尔对这个人的真实好恶（契约 1.6）：合得来 / 公事公办 / 不对付 */
  churchill_feel?: ChurchillFeel;
  /** 好恶的简短中文说明，如「合得来 · 谈完舒坦」 */
  churchill_feel_zh?: string;
}
export interface Faction { id: string; name: string; strength: number; hostile: boolean; }
export interface Politics {
  cabinet_unity: number; commons: number; press: number; public: number; crown: number; generals: number; whitehall: number;
  opposition_threat: number; factions: Faction[];
  /** 内阁合法性（Vic3 式）：数字 + 档位 + 四个来源 */
  legitimacy?: number; legitimacy_tier?: number;
  legitimacy_coverage?: number; legitimacy_excess?: number; legitimacy_spread?: number; legitimacy_approval?: number;
  focus_mult?: number;
  posts?: CabinetPost[];
  axes?: { id: string; name: string; lo: string; hi: string }[];
  faction_ledgers?: FactionLedger[];
  cabinet_actions?: CabinetAction[];
}
export interface CabinetAction {
  id: string; name: string; desc: string; post: string; post_title: string;
  holder: string; holder_name: string; cost: number; cooldown: number;
  cooldown_left: number; available: boolean;
  /** 只能在这些时段做（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
  /** 不可用时的原因（后端可选；现在也包含「不是时候」）。 */
  reason?: string;
}
export interface CabinetPost {
  id: string; title: string; holder: string; holder_name: string; faction: string; military: boolean;
  stance: Record<string, number>;
}
export interface FactionLedger {
  id: string; name: string; weight: number; desc: string; approval: number; tier: number;
  ledger: { key: string; label: string; value: number; weeks_left: number }[];
}
/** 威胁等级（契约 24 §3.2）：极危 / 吃紧 / 交战中 / 平稳 / 无驻军。 */
export type ThreatLevel = 'critical' | 'tense' | 'active' | 'calm' | 'vacant';
/** 一档可选姿态：能不能选、为什么不能选、选了这一档大致是什么效果。 */
export interface AllowedPosture {
  id: PostureId;
  label: string;
  enabled: boolean;
  reason: string;
  effect_short: string;
}
export interface Theater {
  id: string; name: string; posture: Posture; commander: string; strength: number; morale: number; control: number; readiness?: number; foreign?: boolean;
  /** 以下为契约 24 §3.2 新增字段；旧后端 / 旧存档缺失时由前端兜底。 */
  /** 正确的兵力口径：大西洋是「X 支护航舰队」，陆战区是「X.X 师」。 */
  unit_label?: string;
  allied_strength?: number;
  enemy_strength?: number;
  /** 是否已经接敌（无敌军登陆的本土为 false）。 */
  has_contact?: boolean;
  /** 是否海战补给线战区。 */
  is_naval?: boolean;
  /** 管辖的地区 id：点击战区卡片时地图高亮的就是这一片。 */
  region_ids?: string[];
  /** 管辖地区的中文小字，如「伦敦 · 英格兰 · 苏格兰」。 */
  regions_zh?: string;
  threat_level?: ThreatLevel;
  threat_zh?: string;
  /** 参谋建言：怎么分配兵力与姿态。 */
  recommended_hint?: string;
  /** 距离允许再次免费重申训令还剩几天（0 = 可重申）。 */
  reaffirm_cooldown?: number;
  /** 当前压力的一句话说明。 */
  pressure_zh?: string;
  /** 后端下发的 4 档动态姿态；缺失时前端按契约规则推一套。 */
  allowed_postures?: AllowedPosture[];
}
export interface Region {
  id: string; name: string; owner: string; controller: string; terrain: string; vp: number;
  port: number; airbase: number; fort: number; infra: number; cx: number; cy: number; front: boolean; supply: number;
}
export interface Unit {
  id: string; name: string; type: string; owner: string; region: string; strength: number; org: number; exp: number;
  /** 所属战区 id（后端可选；缺失时前端按区域推断） */
  theater?: string;
  /** 士气 0..1（后端可选；缺失时用组织度近似） */
  morale?: number;
  /** 补给 0..1（后端可选；缺失时取所在区域的补给） */
  supply?: number;
  /** 状态短语（后端可选）：集结中 / 交火中 / 休整 */
  status?: string;
}
export interface ProductionLine { id: string; name: string; factories: number; output: number; efficiency: number; stock: number; need: number; }
/** 进行中的课题：除了进度，还有成不成的大致把握。 */
export interface ResearchActive {
  id: string; name: string; progress: number; days_left: number;
  /** 成功的把握（档位词，不给精确概率）。旧后端缺失时按「五五开」。 */
  band?: ResearchBand | string;
  /** 已经试过几次（0 = 第一次）。 */
  attempts?: number;
  /** 被红签催办过几次（催办会压低把握）。 */
  rushed?: number;
  /** 一句话说明什么在帮它、什么在拖它。 */
  note?: string;
}
/** 在排队的课题：失败过的要等几天才能再提。 */
export interface ResearchAvail {
  id: string; name: string; cost: number; days: number;
  band?: ResearchBand | string;
  /** 失败过几次（0 = 没失败过）。 */
  failed?: number;
  /** 还要几天才能再提（0 = 现在就能再提）。 */
  retry_in?: number;
  /** 上一次为什么没成。 */
  failure_note?: string;
}
/** 失败过、眼下既没在做也没做完的课题。 */
export interface ResearchFailed { id: string; name: string; failed: number; note: string; }
export interface Research {
  slots: number; active: ResearchActive[]; available: ResearchAvail[]; completed: string[];
  failed?: ResearchFailed[];
}
export interface Convoy {
  id: string; from: string; to: string; progress: number; threat: number;
  /** 船团规模（艘）与护航舰数（后端可选） */
  ships?: number; escorts?: number; status?: string;
}
/** 驻在某片海区的舰队（后端可选新字段；没有时前端只画船团） */
export interface NavalFleet {
  id: string; name: string; zone: string; kind: string;
  ships: number; threat?: number; escorts?: number; status?: string;
}
export interface Naval { tonnage: number; import_need: number; sinkings_week: number; u_boats: number; escorts: number; convoys: Convoy[]; fleets?: NavalFleet[]; }
export interface Air { fighters: number; bombers: number; losses_week: number; raids_week: number; air_superiority: number; }
export interface Diplomacy { usa: number; ussr: number; dominions: number; free_france: number; india: number; eire: number; spain: number; turkey: number; }
export interface Front { a: string; b: string; attacker: string; progress: number; active: boolean; }
export interface War {
  theaters: Theater[]; regions: Region[]; units: Unit[]; production: ProductionLine[];
  research: Research; naval: Naval; air: Air; diplomacy: Diplomacy; fronts: Front[];
  /** 工厂总数（固定）：军线多一座，民线就少一座 */
  factories_total?: number;
  /** 原料与进口受吨位影响的开工率 */
  raw_eff?: number;
  /** 民用品占比（低于 16% 会挤压消费：配给、黑市、民怨） */
  civilian_share?: number;
  /** 配给恶化累计天数 */
  ration_days?: number;
  /** 战略预备队调防沙盘（契约 1.3）：各战区空军中队 / 护航驱逐舰 / 战略预备师 + 在途转场队列 */
  deployment?: Deployment;
}
export interface Focus {
  id: string; name: string; desc: string; branch: string; tier: number; days: number; state: number; progress: number; /** 互斥的国策 id：其中任何一个完成或进行中，这项就永久封死 */ excl?: string[];
  /** 只能在这些时段开始（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
  /** 现在能不能开始（旧后端缺失时只看 state）。 */
  available?: boolean;
  /** 不能开始的原因（后端可选；现在也包含「不是时候」）。 */
  reason?: string;
}
export interface DiploAction {
  id: string; name: string; target: string; cost: number; cooldown: number; locked: boolean; attitude: number;
  /** 只能在这些时段发起（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
  /** 现在能不能发起（旧后端缺失时按 locked / cooldown 推）。 */
  available?: boolean;
  /** 不能发起的原因（后端可选；现在也包含「不是时候」）。 */
  reason?: string;
}
/** 选项的性格倾向（契约 1.1 / 1.6）：强硬拍板 / 违心陪笑 / 温情 / 繁文缛节 */
export type OptionTone = 'bold' | 'polite' | 'warm' | 'bureaucratic';
/** 选项与丘吉尔当下心境的共振（契约 1.1）：正合心意 / 违背脾气 / 无关 */
export type MoodFit = 'match' | 'clash' | 'neutral';
/** 丘吉尔对一个人的真实好恶（契约 1.6） */
/** 契约 24 §3.4：丘吉尔本人返回 'self'，绝不对本人触发好恶文案。 */
export type ChurchillFeel = 'favored' | 'neutral' | 'disliked' | 'self';
/** 「本日办结」红签可以贴在哪类东西上（契约 1.1） */
export type SlipTargetKind = 'production' | 'research' | 'proposal' | 'intel';
/** 可调拨的战略预备队兵种（契约 1.3） */
export type RedeployAsset = 'air' | 'escorts' | 'divisions';

/** 选项效果胶囊的方向：正向收益 / 代价 / 中性（契约 24 §3.1）。 */
export type ImpactDir = 'up' | 'down' | 'neutral';
/** 一条效果胶囊：一句硬核效果 + 方向。 */
export interface BoxImpact { text: string; dir: ImpactDir; }

export interface BoxOption {
  id: string; label: string; hint: string;
  /** 效果胶囊（契约 24 §3.1）：后端给结构化对象；旧数据是纯字符串时由前端推断方向。 */
  impact?: (BoxImpact | string)[];
  /** 后端判定这一手现在不能批（如 60 天内已重申过训令）。 */
  disabled?: boolean;
  /** 不能批的原因，原样显示给玩家。 */
  disabled_reason?: string;
  /** 赞成阵营（绿标），如 [贝文, 工党]；旧后端缺失时由前端按文案兜底 */
  pros?: string[];
  /** 反对阵营（红标），如 [伍德, 财政部] */
  cons?: string[];
  /** 性格倾向 */
  tone?: OptionTone;
  /** 与当前心境的共振 */
  mood_fit?: MoodFit;
  mood_fit_note?: string;
}
export interface Campaign {
  active: boolean; days_left: number; support: number; target: number; need: number;
  acted_today: boolean;
  /** 旧后端的精确自大值（0–1）：只用来在缺 gaffe_band 时推档，界面上不显示。 */
  hubris?: number;
  /** 三种动作各自的时段窗口。 */
  windows?: WindowMap<CampaignKind>;
  /** 三种动作现在能不能做。 */
  available?: FlagMap<CampaignKind>;
  /** 不能做的原因。 */
  reasons?: ReasonMap<CampaignKind>;
  /** 广播说错话的风险档（0 低 / 1 中 / 2 高）；不再给精确概率。 */
  gaffe_band?: Band;
}

/** 情报：一份评估（断言可能是假的） */
export interface Assessment {
  id: string; topic: string; question: string; claim: string;
  source: string; source_name: string;
  /** 可信度档位（0 低 / 1 中 / 2 高）。 */
  confidence_band?: Band;
  /** 旧后端的精确可信度（0–1）：只用来在缺档位时推档，界面上不显示。 */
  confidence?: number;
  date: string; expires: string; days_left: number;
  state: 'pending' | 'acted' | 'doubted' | 'verified' | 'expired';
  verdict: string;
}
export interface IntelSource {
  id: string; name: string; kind: string; note: string; enabled: boolean;
  reliability_band?: Band; trust_band?: Band;
  /** 经费档（0..5）。 */
  funding_steps?: number;
  /** 旧后端的精确数值（0–1）：只用来在缺档位时推档，界面上不显示。 */
  reliability?: number; trust?: number; funding?: number;
}
/** 正在左右某个战区的情报。 */
export interface IntelMark { theater_id: string; theater_name: string; note: string; days_left: number; /** 真情报的余利（true）/ 假情报或错失的亏空（false） */ good?: boolean; }
/** 仍在生效的谍战行动。 */
export interface IntelOp { id: string; label: string; note: string; days_left: number; }
export interface Intel {
  sources: IntelSource[]; assessments: Assessment[];
  ultra_enabled: boolean; ultra_down_days: number;
  /** 泄露风险档（0 低 / 1 中 / 2 高 / 3 极高）。 */
  ultra_leak_band?: LeakBand;
  /** 旧后端的精确泄露风险（0–1）：只用来在缺档位时推档，界面上不显示。 */
  ultra_leak?: number;
  double_agents: number; double_agents_lost: number;
  spies_caught: number; spies_executed: number; spies_held: number;
  /** 特别行动处经费档（0..5）。 */
  soe_steps?: number;
  /** 旧后端的精确经费（0–1）：只用来在缺档位时推档，界面上不显示。 */
  soe_funding?: number;
  correct_acted: number; wrong_acted: number; missed: number;
  hubris_warn: boolean;
  /** 正在影响战局的情报。 */
  marks?: IntelMark[];
  /** 进行中的谍战行动。 */
  ops?: IntelOp[];
  /** 六种操作各自的时段窗口。 */
  windows?: WindowMap<IntelActionKey>;
  /** 六种操作现在能不能做。 */
  available?: FlagMap<IntelActionKey>;
  /** 不能做的原因。 */
  reasons?: ReasonMap<IntelActionKey>;
}
export interface BoxItem {
  id: string; title: string; from: string; date: string; kind: BoxKind;
  urgent: boolean; requires_decision: boolean; scene: string; read: boolean; preview: string;
  /** 呈文正文（局势生成的那一类）；剧本场景为空 */
  body?: string;
  /** 可批示的选项；非空时这份文件是呈文，直接批示 */
  options?: BoxOption[];
  /** 期限（YYYY-MM-DD）与剩余天数；没有期限时 days_left 为 -1 */
  due?: string;
  days_left?: number;
  /** 批示这份文件要花的小时 */
  hours?: number;
  /** false 时只允许常规批示（家书、医嘱等私人文件）。 */
  allow_styles?: boolean;
  /** 能否贴「本日办结」红签（契约 1.1）：仅行政 / 军工 / 战区 / 科研 / 外交执行类呈文为 true；
   *  下院质询、报界质询、辞呈、家书、医嘱、私人来信一律 false，杜绝语义矛盾。 */
  allow_action_slip?: boolean;
}
/** 在办提案（首相不能直接下令：得提案、过会、等落地） */
export interface Proposal {
  id: string; kind: string; title: string; sponsor: string; sponsor_name: string;
  cost: number; push: number; resist: number; days_left: number; open: boolean; note: string;
}
export interface ProposalPreview {
  ok: boolean; kind: string; title: string; cost: number; base_cost: number;
  push: number; resist: number; authority: number; lead_days: number; accepted: boolean;
  why: string; slots: number; in_flight: number; queue_full: boolean; can_afford: boolean;
  sponsor: string; sponsor_post: string; error?: string;
  /** 主管阁员姓名（契约 2.2 新字段） */
  sponsor_name?: string;
}
export interface SceneBlock {
  type: 'narration' | 'dialogue' | 'direction';
  text: string;
  speaker?: string;
  name?: string;
  /** 前端为避免裁字拆出的同一段落续块。 */
  continuation?: boolean;
}
export interface SceneCast { id: string; name: string; portrait: string; side: 'left' | 'right' | 'center'; }
export interface SceneOption { id: string; label: string; hint: string; tone: Tone; locked: boolean; lock_reason: string; }
export interface Scene {
  id: string; kind: SceneKind; level: SceneLevel; title: string; date: string;
  place: string; place_zh: string; cg: string; illust?: string; music: string;
  cast: SceneCast[]; blocks: SceneBlock[]; options: SceneOption[];
  step: number; steps: number; can_skip: boolean;
}
export interface DiaryEntry { date: string; text: string; }
/** 本时段简报条的一条事实（契约 2.3） */
export interface PhaseSummaryItem {
  kind: 'war' | 'box' | 'family' | 'intel' | 'politics' | 'mind';
  text: string;
}
/** 时段时钟（契约 2.3）：钟点、标签、时间范围与当日进度 */
export interface PhaseClock {
  hour: number;
  label: string;
  range: string;
  day_progress: number;
}
/** 存档槽（契约 2.5） */
export interface SaveSlot {
  slot: string;
  empty: boolean;
  label?: string;
  note?: string;
  saved_at?: string;
  date?: string;
  phase?: Phase;
  day_num?: number;
  headline?: number;
  effort?: number;
  episode?: Episode;
  pending_box?: number;
  political_capital?: number;
  room?: string;
}
export interface EndingInfo { id: string; title: string; unlocked: boolean; }
// ---- V2 核心玩法：危机倒计时板 / 首相桌面筹码 / 双相玩法效应（docs/21 契约） ----
/** 危机紧急度：危急红 / 紧迫金 / 警戒灰（契约 2.1） */
export type CrisisUrgency = 'critical' | 'high' | 'watch';
/** 正在滴答走表的阶段危机（契约 2.1） */
export interface Crisis {
  id: string;
  title: string;
  urgency: CrisisUrgency;
  /** 当前进度与目标：progress >= target 算守住 */
  progress: number;
  target: number;
  /** 倒计时：还剩几天结算 */
  days_left: number;
  /** 每段时间的进度变化（正 = 往好的方向走） */
  trend: number;
  /** 丘吉尔第一人称的危机判断 */
  summary: string;
  /** 失守后果 */
  stakes: string;
  /** 点一下跳到哪个房间（缺省 map） */
  room_hint?: string;
  /** 点一下打开地图室哪个抽屉（战区 / 亲决 / 情报 ……） */
  tab_hint?: string;
}
/** 四种演说基调（契约 2.2） */
export type SpeechTone = 'defiant' | 'warmth' | 'america' | 'mockery';
/** 四处突击视察目标（契约 2.2） */
export type InspectTarget = 'east_end' | 'fighter_cmd' | 'shipyard' | 'home_guard';
/** 四项双面间谍欺骗行动（契约 2.2） */
export type SpyOp = 'decoy_convoy' | 'fake_landing' | 'double_cross' | 'protect_ultra';
/** 首相桌面上的一个主动筹码 */
export interface DeskAction {
  id: string;
  label: string;
  /** 丘吉尔第一人称内心考量 */
  hint: string;
  /** 耗时（小时） */
  hours: number;
  /** 政治资本开销 */
  cost_cap: number;
  available: boolean;
  /** 不可用时的原因（后端可选） */
  reason?: string;
  /** 谍战行动专属：Ultra 泄露风险说明 */
  risk?: string;
  /** 预期战局提振（后端可选；缺失时前端按行动 id 给出契约级说明） */
  effect?: string;
  /** 预计精力消耗百分比（后端可选；缺失时前端按行动 id 兜底） */
  energy_cost?: number;
  /** 只能在这些时段做（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
}
/** 首相桌面（契约 2.2）：三个冷却 + 三组主动筹码 */
export interface Desk {
  speech_cd: number;
  inspect_cd: number;
  spy_cd: number;
  speeches: DeskAction[];
  inspections: DeskAction[];
  spy_ops: DeskAction[];
  /** 轻躁狂「丘吉尔奇谋」（契约 1.5）：4 项高风险高回报的历史奇谋 */
  gambits?: Gambit[];
}
/** 双相心境的真实玩法效应（契约 2.4） */
export interface PlayEffect {
  tone: 'good' | 'warn' | 'bad';
  text: string;
}
/**
 * 红盒子批红（V4 契约 1.1）：只剩「常规批示」与「本日办结」两档。
 * 「交阁员办」这个自相矛盾的万能外壳已彻底废除。
 */
export type DecideStyle = 'normal' | 'push';

// ---- V4：战况透明 / 每日战报 / 首要生死簿 / 调防 / 内阁交易 / 丘吉尔奇谋（docs/23 契约）----
/** 正在激烈交火的地点（契约 1.2） */
/** 交战类型（契约 24 §3.3）：陆战 / 海战 / 空战。 */
export type BattleKind = 'land' | 'sea' | 'air';
/** 战地干预指令：花多少、换来什么、现在能不能用。 */
export interface BattleIntervention {
  id: string;
  label: string;
  cost_zh: string;
  effect_zh: string;
  enabled: boolean;
  reason: string;
}
export interface ActiveBattle {
  region_id: string;
  region_name: string;
  theater_id?: string;
  theater_name?: string;
  /** 交火强度 0..1；缺失时按 0.6 画 */
  intensity?: number;
  note?: string;
  /** 以下为契约 24 §3.3 新增字段；旧后端缺失时由前端兜底。 */
  id?: string;
  kind?: BattleKind;
  /** 状态短语，如「狼群绞杀 · 吨位告急」。 */
  status_zh?: string;
  attacker_name?: string;
  defender_name?: string;
  allied_power?: number;
  axis_power?: number;
  /** 推进度 0..100：我方占多少。 */
  progress?: number;
  allied_loss_today?: string;
  axis_loss_today?: string;
  /** 制空 / 补给等修正，红字明牌列出劣势原因。 */
  modifiers?: string[];
  interventions?: BattleIntervention[];
}
/** 近几天的失守 / 光复（契约 1.2） */
export interface TerritoryChange {
  /** 发生时的游戏内第几天；缺失时按 date 推 */
  day?: number;
  date?: string;
  region_id: string;
  region_name: string;
  from_owner?: string;
  to_owner?: string;
  /** true = 失守（红），false = 光复（金） */
  fell: boolean;
  summary?: string;
}
/** 白厅每日战报（契约 1.2） */
export interface Bulletin {
  date: string;
  casualties_today: number;
  casualties_total: number;
  civilian_today: number;
  civilian_total: number;
  enemy_losses_today: number;
  sunk_today_kt: number;
  active_battles: ActiveBattle[];
  territory_changes: TerritoryChange[];
  headline_note: string;
}
/** 首要生死簿的一步直达动作（契约 1.2） */
export interface DirectiveStep {
  label: string;
  /** 目标房间：map / focus / cabinet / study / chartwell / diary */
  room: string;
  /** 地图室抽屉名（战区 / 调防 / 生产 / 科研 / 海空 / 外交 / 情报 / 亲决 / redbox） */
  tab?: string;
  /** 要飞过去定位的区域 id */
  region_id?: string;
  /** 要直接打开的红盒子文件 id */
  box_id?: string;
}
export type DirectiveUrgency = 'critical' | 'high' | 'watch';
/** 眼下头等大事（契约 1.2） */
export interface Directive {
  title: string;
  urgency: DirectiveUrgency;
  days_left: number;
  progress: number;
  target: number;
  why: string;
  steps: DirectiveStep[];
}
/** 一个战区当前分到的战略预备队（契约 1.3） */
export interface DeploymentTheater {
  id: string;
  name: string;
  air: number;
  escorts: number;
  divisions: number;
}
/** 在途转场队列里的一项（契约 1.3） */
export interface TransitItem {
  id: string;
  asset: RedeployAsset;
  asset_zh: string;
  amount: number;
  from: string;
  to: string;
  days_left: number;
}
/** 战略预备队调防沙盘（契约 1.3） */
export interface Deployment {
  theaters: DeploymentTheater[];
  in_transit: TransitItem[];
}
/** 一笔进行中的私下政治承诺（契约 1.4） */
export interface CabinetDeal {
  id: string;
  person: string;
  person_name: string;
  promise: string;
  promise_zh: string;
  days_left: number;
  reward_zh: string;
  penalty_zh: string;
  fulfilled: boolean;
}
/** 可发起的交易模板（契约 1.4） */
export interface DealOption {
  id: string;
  label: string;
  desc: string;
  target_hint: string;
  cost_note: string;
}
/** 内阁私下交易快照（契约 1.4） */
export interface CabinetState {
  deals_active: CabinetDeal[];
  deal_options: DealOption[];
}
/** 一项丘吉尔奇谋（契约 1.5） */
export interface Gambit {
  id: string;
  title: string;
  desc: string;
  hours: number;
  capital: number;
  cooldown_days: number;
  available: boolean;
  /** 不可用时的原因（解锁门槛 / 冷却 / 资本 / 时间） */
  reason: string;
  risk_note: string;
  reward_note: string;
  /** 冷却还剩几天（后端可选） */
  cooldown_left?: number;
  /** 只能在这些时段发动（「晨·昼」；「随时」= 不限）。旧后端缺失时按「随时」。 */
  window?: string;
}

export interface State {
  rev: number;
  game: GameInfo;
  time: TimeInfo;
  headline: Headline;
  modifiers?: Modifier[];
  mind: Mind;
  body: Body;
  schedule: Schedule;
  people: Person[];
  politics: Politics;
  war: War;
  focuses?: Focus[];
  diplo_actions?: DiploAction[];
  box: BoxItem[];
  /** 在办提案队列与名额 */
  intel?: Intel;
  /** 紧迫危机条：2~3 个正在滴答走表的阶段危机（契约 2.1） */
  crises?: Crisis[];
  /** 首相桌面：演说 / 视察 / 谍战三组主动筹码与冷却（契约 2.2） */
  desk?: Desk;
  /** 「本日办结」红签今日还剩几张（契约 1.1；每天 08:00 重置为 2） */
  action_slips_left?: number;
  action_slips_max?: number;
  /** 白厅每日战报：昨日伤亡 / 正在激战 / 失守与光复（契约 1.2） */
  bulletin?: Bulletin;
  /** 眼下头等大事：最要紧的目标 + 3 步一键直达（契约 1.2） */
  directive?: Directive;
  /** 内阁私下政治交易：在办承诺与可发起模板（契约 1.4） */
  cabinet?: CabinetState;
  proposals?: Proposal[];
  effort?: number; stall_days?: number; unready_days?: number; tempo?: number;
  /** 怠政：红盒子里有可批的呈文，却连续多少天一件公事都没办；idle_drain 是今天要掉的政权资本 */
  idle_days?: number; idle_drain?: number;
  /** 1945 竞选：首相也是候选人 */
  campaign?: Campaign;
  box_pending?: number; box_full?: boolean;
  proposal_slots?: number;
  proposal_authority?: number;
  /** 时间预算：这一段还剩几小时可办公（由作息决定） */
  hours_left?: number;
  hours_phase_total?: number;
  hours_used_today?: number;
  scene: Scene | null;
  diary: DiaryEntry[];
  toasts: string[];
  /** toasts[i] 的唯一序号 = toast_first + i（后端提供；mock 模式没有） */
  toast_first?: number;
  /** 本时段发生了什么（契约 2.3 新字段；缺失时前端自己兜底） */
  phase_summary?: PhaseSummaryItem[];
  /** 时段时钟（契约 2.3 新字段；缺失时前端按 phase 推算） */
  phase_clock?: PhaseClock;
  /** 可选扩展：后端若提供则直接使用，否则从 war.diplomacy 取 */
  stat?: Record<string, number>;
  flags?: Record<string, unknown>;
  endings: { current: string | null; list: EndingInfo[] };
}

// ---- 命令 ----
export type Command =
  | { cmd: 'advance' }
  | { cmd: 'next' }
  | { cmd: 'pause' } | { cmd: 'resume' }
  | { cmd: 'speed'; value: number }
  | { cmd: 'choose'; scene: string; option: string }
  | { cmd: 'skip_scene' }
  | { cmd: 'set_schedule'; blocks: ScheduleBlock[] }
  | { cmd: 'set_posture'; theater: string; posture: Posture }
  | { cmd: 'set_production'; line: string; factories: number }
  | { cmd: 'start_research'; tech: string }
  | { cmd: 'start_focus'; id: string }
  | { cmd: 'cabinet_action'; id: string }
  | { cmd: 'coping'; kind: string }
  | { cmd: 'diplo'; id: string }
  | { cmd: 'set_med'; drug: 'barbiturate' | 'amphetamine'; dose: number }
  | { cmd: 'doctor'; action: 'ect' | 'insulin' | 'rest' | 'therapy' }
  | { cmd: 'mark_read'; box: string }
  /** 拆阅红盒子里的文件：挂有场景则打开场景，没有则标记已读（契约 2.1） */
  | { cmd: 'open_box'; box: string }
  /**
   * 批红（契约 1.1）：action_slip = true（或 style === 'push'）时贴一张「本日办结」红签，
   * 消耗 1 张红签 + 1 点政权资本，强力放大收益并推进危机。旧后端只认 style，两者都发。
   */
  | { cmd: 'decide_box'; box: string; option: string; action_slip?: boolean; style?: DecideStyle }
  /** 给产线 / 科研 / 提案 / 情报贴一张「本日办结」红签（契约 1.1） */
  | { cmd: 'use_action_slip'; target_kind: SlipTargetKind; target_id: string }
  /** 战略预备队跨战区调防（契约 1.3）：amount 1..4，带转场在途天数 */
  | { cmd: 'redeploy'; asset: RedeployAsset; from_theater: string; to_theater: string; amount: number }
  /** 内阁私下政治交易：14 天期承诺换当场倒戈支持（契约 1.4） */
  | { cmd: 'cabinet_deal'; person: string; promise: string }
  /** 战地紧急干预（契约 24 §3.3）：同一战区每类干预 5 天冷却。 */
  | { cmd: 'battle_intervene'; battle_id: string; theater_id: string; action: string }
  /** 发动一项丘吉尔奇谋（契约 1.5） */
  | { cmd: 'launch_gambit'; id: string }
  /** 战时演说：四种基调（冷却 7 天） */
  | { cmd: 'pm_speech'; tone: SpeechTone }
  /** 突击视察：四处目标（冷却 5 天） */
  | { cmd: 'pm_inspect'; target: InspectTarget }
  /** XX 双面间谍欺骗行动（冷却 6 天） */
  | { cmd: 'spy_op'; op: SpyOp }
  | { cmd: 'intel_decide'; id: string; action: 'act' | 'doubt' | 'verify' }
  | { cmd: 'intel_ultra'; on: boolean }
  | { cmd: 'intel_fund'; target: string }
  | { cmd: 'intel_spy'; action: string }
  | { cmd: 'campaign'; kind: 'broadcast' | 'tour' | 'silence' }
  | { cmd: 'propose'; kind: string; payload: string; extra?: number }
  | { cmd: 'cancel_proposal'; id: string }
  | { cmd: 'proposal_preview'; kind: string; payload: string; extra?: number }
  | { cmd: 'save'; slot: string; label?: string; note?: string; room?: string }
  | { cmd: 'load'; slot: string }
  | { cmd: 'delete_save'; slot: string }
  | { cmd: 'rename_save'; slot: string; label?: string; note?: string }
  /** 查特韦尔：与家人 / 人物线互动（契约 2.4） */
  | { cmd: 'person_action'; person: string; action: string }
  /** 宠物互动（契约 2.4）：不耗小时，每天一次 */
  | { cmd: 'pet_interact'; pet: string }
  | { cmd: 'set_config'; key: string; value: boolean | string | number }
  | { cmd: 'restart'; prologue?: boolean; difficulty?: 'standard' | 'hard' }
  | { cmd: 'debug'; action: string; [k: string]: unknown };

// ---- 地图数据（assets/map/regions.json）----
export interface MapRegion {
  id: string; name: string; name_en: string; owner: string; controller: string;
  terrain: string; vp: number; port: number; airbase: number; fort: number; infra: number;
  cx: number; cy: number; poly: number[][]; neighbors: string[];
}
export interface MapSeaZone { id: string; name: string; cx: number; cy: number; poly: number[][]; }
export interface MapCity { id: string; name: string; x: number; y: number; kind: string; }
export interface MapLabel { text: string; x: number; y: number; size: number; angle: number; }
export interface MapData {
  meta: { width: number; height: number; projection: string; lat0: number; lon0: number };
  regions: MapRegion[]; sea_zones: MapSeaZone[]; cities: MapCity[]; labels: MapLabel[];
}
