// 开发用假状态：在 C++ 核心未就绪时驱动界面。字段与 types.ts 完全一致。
import type { Crisis, Desk, DeskAction, Person, PersonAction, State, ChartPoint, Episode, Scene } from './types';
import { defaultDesk, normalizeV4State } from './util/v2';
import { fallbackTreatments } from './util/treatments';

/** 1940 年 5 月的三条阶段危机（契约 2.1 的形状；文案一律丘吉尔第一人称） */
function mockCrises(): Crisis[] {
  return [
    {
      id: 'dunkirk_window', title: '敦刻尔克撤退窗口', urgency: 'critical',
      progress: 42, target: 100, days_left: 12, trend: -3,
      summary: '海峡那边三十多万人挤在海滩上，我得在德军合围前抢出船和制空权。',
      stakes: '守不住：国家意志重挫，陆军主力折损大半',
      room_hint: 'map', tab_hint: '战区',
    },
    {
      id: 'cabinet_appeasers', title: '内阁主和派暗流', urgency: 'high',
      progress: 35, target: 100, days_left: 9, trend: -2,
      summary: '哈利法克斯那帮人还在等我松口去试探墨索里尼。得让他们看见我根本不打算谈。',
      stakes: '压不住：内阁分裂，政权资本与下院支持一起塌',
      room_hint: 'map', tab_hint: '亲决',
    },
    {
      id: 'atlantic_lifeline', title: '大西洋吨位生命线', urgency: 'watch',
      progress: 55, target: 100, days_left: 20, trend: 1,
      summary: '狼群咬得越来越凶，护航舰却不够用。船坞里每多一艘商船，岛上就多一口饭。',
      stakes: '断线：进口崩盘，工厂停工，战争在补给上输掉',
      room_hint: 'map', tab_hint: '海空',
    },
  ];
}

function chart(days: number, fn: (i: number) => { v: number; a: number; ep: Episode }): ChartPoint[] {
  const out: ChartPoint[] = [];
  const start = new Date(Date.UTC(1940, 4, 10));
  for (let i = days - 1; i >= 0; i--) {
    const d = new Date(start.getTime() - i * 86400000);
    const iso = d.toISOString().slice(0, 10);
    out.push({ d: iso, ...fn(days - 1 - i) });
  }
  return out;
}

export function mockScene(): Scene {
  return {
    id: '1940-05-10-night', kind: 'setpiece', level: 'A', title: '海军部，夜', date: '1940-05-10',
    place: 'admiralty_boardroom', place_zh: '海军部会议室', cg: 'admiralty_boardroom', music: 'theme_darkest_hour',
    cast: [
      { id: 'colville', name: '柯尔维尔', portrait: 'colville', side: 'right' },
      { id: 'thompson', name: '汤普森', portrait: 'thompson', side: 'right' },
    ],
    blocks: [
      { type: 'narration', text: '海军部大楼的灯还亮着。' },
      { type: 'narration', text: '你站在窗前，手里是半截雪茄。窗外是伦敦，窗外什么也看不见——灯火管制把一座城变成了墨水。' },
      { type: 'narration', text: '下午五点，国王问你愿不愿意组阁。你说愿意。' },
      { type: 'narration', text: '你没有说的是：这一天你等了三十年。' },
      { type: 'narration', text: '“我感到自己正与命运同行，”多年以后你会这样写，“过去的一切，都只是为这一刻做的准备。”' },
      { type: 'narration', text: '——多年以后。此刻你只觉得饿。' },
      { type: 'direction', text: '门开了。柯尔维尔站在门口，笔记本已经翻开。他二十四岁，还相信上司说的话都会被写进历史。' },
      { type: 'dialogue', speaker: 'colville', name: '柯尔维尔', text: '首相？' },
      { type: 'dialogue', speaker: 'churchill', name: '丘吉尔', text: '通知张伯伦先生，哈利法克斯勋爵，艾德礼先生，格林伍德先生。明天上午十一点，战时内阁。' },
      { type: 'dialogue', speaker: 'colville', name: '柯尔维尔', text: '是，首相。' },
      { type: 'narration', text: '首相。' },
      { type: 'narration', text: '这个词落在房间里，像一枚硬币落在桌上。' },
      { type: 'narration', text: '你想起父亲。他死的时候四十五岁，比你现在小二十一岁。他从来没有对你说过一句完整的话。' },
    ],
    options: [
      { id: 'accept', label: '接受国王的任命', hint: '命运。或者是工作。', tone: 'normal', locked: false, lock_reason: '' },
      { id: 'defer_halifax', label: '请国王改任哈利法克斯', hint: '上院领袖，温和，稳健。国王本来就更想要他。', tone: 'normal', locked: false, lock_reason: '' },
      { id: 'delay', label: '先回海军部，天亮再答复', hint: '你需要时间。问题是，荷兰人没有时间。', tone: 'depressive', locked: false, lock_reason: '' },
    ],
    step: 0, steps: 2, can_skip: false,
  };
}

/** 家人动作（后端 actions 形状）：cooldownLeft 天冷却；每项带时段窗口。 */
function famActions(cooldownLeft: number): PersonAction[] {
  const mk = (id: string, label: string, hint: string, hours: number, cost_cap: number, window: string): PersonAction =>
    ({ id, label, hint, hours, cost_cap, cooldown_left: cooldownLeft, available: cooldownLeft <= 0, reason: cooldownLeft > 0 ? `还要等 ${cooldownLeft} 天` : '', window });
  return [
    mk('dine', '共进晚餐', '抽出 1 小时同桌吃饭。缓解疲倦与孤独，增进家庭和睦。', 1, 0, '暮'),
    mk('letter', '亲笔写信', '写一封亲笔信，或打一通电话。', 1, 0, '随时'),
    mk('confide', '倾诉烦忧', '把心里的重担说出来。缓和低落与压力，对方会替你担心。', 1, 0, '昼·暮'),
    mk('chartwell_time', '查特韦尔散步', '回查特韦尔砌墙、在园子里走走。大幅减压。', 1, 0, '晨·昼'),
  ];
}

/** 人物线动作：召见私谈 / 手写便笺 / 私下邀宴（邀宴是邀约：对方可以婉拒）。 */
function routeActions(cooldownLeft: number): PersonAction[] {
  const mk = (id: string, label: string, hint: string, hours: number, cost_cap: number, window: string): PersonAction =>
    ({ id, label, hint, hours, cost_cap, cooldown_left: cooldownLeft, available: cooldownLeft <= 0, reason: cooldownLeft > 0 ? `还要等 ${cooldownLeft} 天` : '', window });
  return [
    mk('summon', '召见私谈', '关起门谈一刻钟。提升信任，或缓和怨气。', 1, 0, '晨·昼'),
    mk('note', '手写便笺', '写一张便笺让人送去。维持联系。', 1, 0, '随时'),
    { ...mk('dinner', '私下邀宴', '在唐宁街请他吃一顿饭。显著降怨气。', 1, 2, '暮'), invite: true, odds: '多半会来' },
  ];
}

/** 莫兰诊室四项治疗的时段窗口。 */
const TREATMENT_WINDOW: Record<string, string> = { rest: '暮·夜', therapy: '昼·暮', insulin: '晨·昼', ect: '晨·昼' };

/** 首相桌面：四张演说卡 / 四张视察卡 / 四项谍战行动，各带时段窗口。 */
function mockDesk(): Desk {
  const desk = defaultDesk();
  const win = (list: DeskAction[], window: string): DeskAction[] => list.map((a) => ({ ...a, window }));
  desk.speeches = win(desk.speeches, '晨·昼');
  desk.inspections = win(desk.inspections, '昼');
  desk.spy_ops = win(desk.spy_ops, '暮·夜');
  return desk;
}

export function mockState(): State {
  const state: State = {
    rev: 1,
    game: { version: '0.1.0', lang: 'zh-CN', safe_mode: false, auto_daily: false, reduce_motion: false, prologue: false, difficulty: 'standard' },
    time: { tick: 0, date: '1940-05-10', time: '08:00', weekday: '星期五', day: 0, phase: 'morning', paused: true, speed: 1 },
    headline: {
      national_will: 62, political_capital: 55, war_support: 58, cabinet_unity: 60, commons: 58, press: 55,
      public: 57, crown: 62, generals: 55, tonnage: 18.2, ic: 32, manpower: 1.2,
    },
    mind: {
      valence: 0.12, activation: 0.55, episode: 'euthymia', episode_zh: '正常', episode_days: 0, severity: 0, prodrome: 0,
      sleep_debt: 1.5, regularity: 0.62, allostatic: 0.31, kindling: 0.12, cognition: 0.86, willpower: 0.71,
      meaning: 0.66, insight: 0.8, impulsivity: 0.25, rapid_cycling: false, psychosis: false, mixed: false,
      slots: 5, slots_max: 6, reactivity: 1.0, anhedonia: 0, grandiosity: 0,
      warning_signs: [{ id: 'sleep_short', zh: '睡眠减少' }],
      meaning_sources: { destiny: 0.5, duty: 0.6, family: 0.7, civilization: 0.6, art: 0.4, friendship: 0.5 },
      meds: { barbiturate: 0, amphetamine: 0, ect: 0, insulin: 0, therapy: 0, therapy_count: 0, rest_count: 0 },
      treatment_cooldowns: { rest: 0, therapy: 0, insulin: 0, ect: 0 },
      play_effects: [
        { tone: 'good', text: '心绪平稳：批示与提案按常态落地，不偏不倚' },
        { tone: 'warn', text: '没有加成也没有盲区：想放大战果，只能靠朱笔督办' },
      ],
      chart: chart(90, (i) => {
        const t = i / 90;
        const v = 0.12 + 0.18 * Math.sin(t * 9) + 0.06 * Math.sin(t * 31);
        const a = 0.55 + 0.12 * Math.cos(t * 7);
        const ep: Episode = v > 0.4 ? 'hypomania' : v < -0.5 ? 'depression' : 'euthymia';
        return { v: Math.max(-1, Math.min(1, v)), a, ep };
      }),
    },
    body: { health: 0.82, energy: 0.7, alcohol: 0.1, tobacco: 0.4, heart: 0.8, liver: 0.85, last_sleep: { hours: 7, quality: 0.8, bedtime: '03:00', wake: '08:00' } },
    schedule: {
      blocks: [
        { start: 8, end: 9, activity: 'bath' }, { start: 9, end: 10, activity: 'box' }, { start: 10, end: 11, activity: 'cos' },
        { start: 11, end: 13, activity: 'cabinet' }, { start: 13, end: 14, activity: 'lunch' }, { start: 14, end: 15, activity: 'nap' },
        { start: 15, end: 18, activity: 'work' }, { start: 18, end: 19, activity: 'garden' }, { start: 19, end: 20, activity: 'dinner' },
        { start: 20, end: 23, activity: 'work' }, { start: 23, end: 3, activity: 'night_work' }, { start: 3, end: 8, activity: 'sleep' },
      ],
      regularity: 0.62, sleep_need: 7.5,
      activities: [
        { id: 'bath', zh: '沐浴', dur: 1 }, { id: 'box', zh: '红盒子', dur: 1 }, { id: 'cos', zh: '参谋长会议', dur: 1 },
        { id: 'cabinet', zh: '战时内阁', dur: 2 }, { id: 'lunch', zh: '午餐', dur: 1 }, { id: 'nap', zh: '午睡', dur: 1 },
        { id: 'work', zh: '案头工作', dur: 3 }, { id: 'garden', zh: '花园', dur: 1 }, { id: 'dinner', zh: '晚餐', dur: 1 },
        { id: 'painting', zh: '绘画', dur: 2 }, { id: 'bricklaying', zh: '砌砖', dur: 2 }, { id: 'reading', zh: '阅读', dur: 1 },
        { id: 'family', zh: '家人', dur: 2 }, { id: 'night_work', zh: '夜间工作', dur: 4 }, { id: 'sleep', zh: '睡眠', dur: 5 },
      ],
    },
    people: [
      { id: 'churchill', name: '温斯顿·丘吉尔', short: '丘吉尔', role: '首相', route: false, trust: 100, respect: 100, intimacy: 100, resentment: 0, stage: 3, mood: 'steady', where: 'no10', portrait: 'churchill', alive: true, bio: '首相本人。1940 年 5 月 10 日接下国王的组阁任命。', is_family: false, recent_note: '这是你自己：没有好恶，也不做自我交易。' },
      { id: 'clementine', name: '克莱门汀·丘吉尔', short: '克莱门汀', role: '妻子', route: true, trust: 72, respect: 78, intimacy: 74, resentment: 8, stage: 3, mood: 'calm', where: 'no10', portrait: 'clementine', alive: true, bio: '丘吉尔的妻子。自由党人，厌恶托利党。在三十年的婚姻里，她是他的锚，也是他的镜子。', is_family: true, recent_note: '今早从查特韦尔捎来一封短笺，问你昨晚睡了几个钟头。', actions: famActions(0) },
      { id: 'mary', name: '玛丽·丘吉尔', short: '玛丽', role: '幼女', route: true, trust: 80, respect: 70, intimacy: 82, resentment: 2, stage: 3, mood: 'bright', where: 'chartwell', portrait: 'mary', alive: true, bio: '家中最小的孩子。父亲的旅伴，家里的太阳。', is_family: true, recent_note: '在园子里给你留了一排刚开的玫瑰，说是给爸爸的。' },
      { id: 'sarah', name: '莎拉·丘吉尔', short: '莎拉', role: '次女', route: true, trust: 55, respect: 58, intimacy: 60, resentment: 18, stage: 2, mood: 'restless', where: 'london', portrait: 'sarah', alive: true, bio: '演员。1936 年嫁给维克·奥利弗，伤了父母的心。敏感，骄傲，脆弱。', is_family: true, recent_note: '剧团在西区排新戏，她问你能不能来看首演。' },
      { id: 'randolph', name: '伦道夫·丘吉尔', short: '伦道夫', role: '独子', route: true, trust: 48, respect: 52, intimacy: 50, resentment: 26, stage: 2, mood: 'restless', where: 'london', portrait: 'randolph', alive: true, bio: '家中唯一的男孩。赌徒，酗酒，聪明，冲动。', is_family: true, recent_note: '又有人替他还了一笔马场上的债，数目不小。' },
      { id: 'diana', name: '黛安娜·丘吉尔', short: '黛安娜', role: '长女', route: true, trust: 50, respect: 48, intimacy: 46, resentment: 20, stage: 2, mood: 'low', where: 'london', portrait: 'diana', alive: true, bio: '长女。1939 年精神崩溃。家里最沉默的那一个。', is_family: true, recent_note: '这周没有出门。克莱门汀说她在等你先开口。' },
      { id: 'colville', name: '约翰·柯尔维尔', short: '柯尔维尔', role: '私人秘书', route: true, trust: 74, respect: 70, intimacy: 55, resentment: 2, stage: 3, mood: 'bright', where: 'storeys_gate', portrait: 'colville', alive: true, bio: '私人秘书，二十四岁。他的日记是这场战争最清醒的旁观者。', is_family: false, recent_note: '把今天的口授整理成三份备忘录，字迹干净。', actions: routeActions(0) },
      { id: 'moran', name: '莫兰勋爵', short: '莫兰医生', role: '医生', route: true, trust: 58, respect: 52, intimacy: 35, resentment: 10, stage: 2, mood: 'calm', where: 'no10', portrait: 'moran', alive: true, bio: '查尔斯·麦克莫兰·威尔逊。医生。', is_family: false, recent_note: '量过你的脉搏，没说话，在本子上记了一行。' },
      { id: 'halifax', name: '哈利法克斯勋爵', short: '哈利法克斯', role: '外交大臣', route: true, trust: 38, respect: 55, intimacy: 20, resentment: 30, stage: 1, mood: 'calm', where: 'no10', portrait: 'halifax', alive: true, bio: '上院领袖。国王更想要他当首相。', is_family: false, recent_note: '在午餐时提到"试探一下墨索里尼"，首相没有接话。' },
      { id: 'attlee', name: '克莱门特·艾德礼', short: '艾德礼', role: '工党领袖', route: true, trust: 50, respect: 58, intimacy: 25, resentment: 14, stage: 2, mood: 'calm', where: 'no10', portrait: 'attlee', alive: true, bio: '工党领袖。安静，瘦削，从不提高嗓门。', is_family: false, recent_note: '在内阁会议上只说了两句话，两句都在点上。' },
      { id: 'bevin', name: '欧内斯特·贝文', short: '贝文', role: '劳工大臣', route: true, trust: 30, respect: 45, intimacy: 12, resentment: 38, stage: 1, mood: 'blunt', where: 'no10', portrait: 'bevin', alive: true, bio: '码头工人领袖。1926 年大罢工时与丘吉尔是对头。', is_family: false, recent_note: '为码头工人的配给问题拍了桌子。' },
      { id: 'chamberlain', name: '内维尔·张伯伦', short: '张伯伦', role: '枢密院议长', route: true, trust: 42, respect: 50, intimacy: 30, resentment: 22, stage: 1, mood: 'tired', where: 'no10', portrait: 'chamberlain', alive: true, bio: '前任首相。慕尼黑的人。', is_family: false, recent_note: '今天在内阁里第一次没有反对你的提案。' },
      { id: 'george_vi', name: '乔治六世', short: '国王', role: '国王', route: true, trust: 62, respect: 66, intimacy: 30, resentment: 4, stage: 2, mood: 'calm', where: 'buckingham', portrait: 'george_vi', alive: true, bio: '乔治六世。口吃，腼腆，在战争中找到了自己的声音。', is_family: false, recent_note: '昨晚的会面很短，陛下问了法国战线的进展。' },
      { id: 'roosevelt', name: '富兰克林·罗斯福', short: '罗斯福', role: '美国总统', route: true, trust: 40, respect: 55, intimacy: 25, resentment: 6, stage: 1, mood: 'calm', where: 'washington', portrait: 'roosevelt', alive: true, bio: '美国总统。丘吉尔叫他"富兰克林"。', is_family: false, recent_note: '特使私下问起驱逐舰换基地的可能。' },
      { id: 'eden', name: '安东尼·艾登', short: '艾登', role: '战争事务大臣', route: true, trust: 66, respect: 62, intimacy: 40, resentment: 10, stage: 2, mood: 'steady', where: 'no10', portrait: 'eden', alive: true, bio: '保守党里的少壮派。英俊，谨慎，替丘吉尔打理战争事务。', is_family: false, recent_note: '把地中海的补给报表压在了首相的桌上。', actions: routeActions(0) },
      { id: 'beaverbrook', name: '比弗布鲁克勋爵', short: '比弗布鲁克', role: '飞机生产大臣', route: true, trust: 72, respect: 58, intimacy: 52, resentment: 12, stage: 2, mood: 'restless', where: 'no10', portrait: 'beaverbrook', alive: true, bio: '报业大王，加拿大人。吵得最凶，也最能出活。', is_family: false, recent_note: '又闯进唐宁街报喜：战斗机产量提前一周达标。', actions: routeActions(0) },
      { id: 'pound', name: '达德利·庞德', short: '庞德', role: '第一海务大臣', route: true, trust: 55, respect: 60, intimacy: 22, resentment: 16, stage: 2, mood: 'watchful', where: 'admiralty', portrait: 'pound', alive: true, bio: '海军元帅。护航与吨位都在他手里，说话一板一眼。', is_family: false, recent_note: '请求把大西洋的护航舰再压两艘。', actions: routeActions(0) },
      { id: 'alan_brooke', name: '艾伦·布鲁克', short: '布鲁克', role: '帝国总参谋长', route: true, trust: 58, respect: 64, intimacy: 20, resentment: 18, stage: 2, mood: 'sharp', where: 'war_office', portrait: 'alan_brooke', alive: true, bio: '帝国总参谋长。日记里骂首相骂得最凶，也最懂仗该怎么打。', is_family: false, recent_note: '在作战室里把一份冒险方案划掉了。', actions: routeActions(0) },
    ] as Person[],
    politics: {
      cabinet_unity: 60, commons: 58, press: 55, public: 57, crown: 62, generals: 55, whitehall: 60, opposition_threat: 35,
      factions: [
        { id: 'halifax', name: '哈利法克斯派', strength: 40, hostile: false },
        { id: 'tory_rebel', name: '托利党后排', strength: 30, hostile: false },
        { id: 'labour_left', name: '工党左翼', strength: 25, hostile: false },
      ],
      posts: [
        { id: 'pm', title: '首相', holder: 'churchill', holder_name: '丘吉尔', faction: 'tory', military: false, stance: { empire: 1, fiscal: 0, germany: -2 } },
        { id: 'lord_president', title: '枢密院议长', holder: 'chamberlain', holder_name: '张伯伦', faction: 'tory', military: false, stance: { empire: 1, fiscal: 1, germany: 2 } },
        { id: 'foreign', title: '外交大臣', holder: 'halifax', holder_name: '哈利法克斯', faction: 'tory', military: false, stance: { empire: 1, fiscal: 0, germany: 2 } },
        { id: 'labour', title: '劳工大臣', holder: 'attlee', holder_name: '艾德礼', faction: 'labour', military: false, stance: { empire: -2, fiscal: -1, germany: -2 } },
        { id: 'war', title: '陆军大臣', holder: 'eden', holder_name: '艾登', faction: 'tory', military: false, stance: { empire: 0, fiscal: 0, germany: -1 } },
        { id: 'air', title: '飞机生产大臣', holder: 'beaverbrook', holder_name: '比弗布鲁克', faction: 'tory', military: false, stance: { empire: -1, fiscal: -1, germany: -1 } },
        { id: 'cgs', title: '帝国总参谋长', holder: 'alan_brooke', holder_name: '艾伦·布鲁克', faction: 'crossbench', military: true, stance: { empire: 1, fiscal: 0, germany: -2 } },
        { id: 'first_lord', title: '第一海务大臣', holder: 'pound', holder_name: '庞德', faction: 'crossbench', military: true, stance: { empire: 1, fiscal: 0, germany: -1 } },
      ],
      axes: [
        { id: 'germany', name: '对德态度', lo: '抵抗到底', hi: '谈判求和' },
        { id: 'fiscal', name: '财政', lo: '扩张与福利', hi: '紧缩' },
        { id: 'empire', name: '帝国', lo: '自治与让渡', hi: '帝国优先' },
      ],
      // 内阁行动：各带时段窗口；不在窗口里时 available 为假，reason 写明「现在不是时候」
      cabinet_actions: [
        { id: 'appease_labour', name: '安抚工党', desc: '艾德礼去工会走一趟。工党的好感会涨，内阁会稳一点。', post: 'labour', post_title: '劳工大臣', holder: 'attlee', holder_name: '艾德礼', cost: 2, cooldown: 21, cooldown_left: 0, available: true, window: '晨·昼', reason: '' },
        { id: 'calm_the_backbenches', name: '安抚后排', desc: '外交大臣在下院走廊里跟后排议员喝茶。反对派的火气会小一点。', post: 'foreign', post_title: '外交大臣', holder: 'halifax', holder_name: '哈利法克斯', cost: 2, cooldown: 21, cooldown_left: 0, available: true, window: '昼', reason: '' },
        { id: 'inspect_the_front', name: '视察前线', desc: '陆军大臣去一趟战区。部队的士气会涨，将领会更服气。', post: 'war', post_title: '陆军大臣', holder: 'eden', holder_name: '艾登', cost: 3, cooldown: 28, cooldown_left: 0, available: true, window: '昼·暮', reason: '' },
        { id: 'reorganise_the_staff', name: '整顿参谋部', desc: '帝国总参谋长把作战计划重新排一遍。准备度会涨。', post: 'cgs', post_title: '帝国总参谋长', holder: 'alan_brooke', holder_name: '艾伦·布鲁克', cost: 3, cooldown: 28, cooldown_left: 0, available: true, window: '晨', reason: '' },
        { id: 'convoy_review', name: '护航体系复核', desc: '第一海务大臣重新排一遍护航表。击沉会少一点。', post: 'first_lord', post_title: '第一海务大臣', holder: 'pound', holder_name: '庞德', cost: 3, cooldown: 30, cooldown_left: 0, available: true, window: '暮', reason: '' },
        { id: 'air_defence_review', name: '防空部署复核', desc: '飞机生产大臣把战斗机中队重新部署。制空会好一点。', post: 'air', post_title: '飞机生产大臣', holder: 'beaverbrook', holder_name: '比弗布鲁克', cost: 3, cooldown: 30, cooldown_left: 0, available: true, window: '晨·昼', reason: '' },
      ],
    },
    war: {
      theaters: [
        {
          id: 'home', name: '本土', posture: 'defend', commander: 'alan_brooke', strength: 26, morale: 0.72, control: 0.96, readiness: 0.62,
          unit_label: '26.0 师', allied_strength: 26, enemy_strength: 0, has_contact: false, is_naval: false,
          region_ids: ['uk_london', 'uk_southeast', 'uk_southwest', 'uk_east', 'uk_midlands', 'uk_north', 'uk_northeast', 'uk_wales', 'uk_scotland', 'uk_northern_ireland'],
          regions_zh: '伦敦 · 英格兰 · 苏格兰',
          threat_level: 'calm', threat_zh: '无地面接敌 · 防空戒备',
          pressure_zh: '本土没有登陆敌军，眼下的压力全在夜里的空袭。',
          recommended_hint: '本土无登陆敌军，可抽调部分预备师或空军支援外线，但勿让本土制空跌破五成。',
          reaffirm_cooldown: 0,
          allowed_postures: [
            { id: 'defend', label: '防空整备', enabled: true, reason: '', effect_short: '稳步恢复准备度，消耗最低' },
            { id: 'hold', label: '全国戒备', enabled: true, reason: '', effect_short: '大幅压低空袭平民伤亡，略耗补给与准备' },
            { id: 'attack', label: '主动攻势', enabled: false, reason: '本土当前无登陆敌军，不能发起地面攻势', effect_short: '' },
            { id: 'retreat', label: '有序撤退', enabled: false, reason: '本土防线无可退之路', effect_short: '' },
          ],
        },
        {
          id: 'france', name: '法国', posture: 'hold', commander: 'gort', strength: 13, morale: 0.6, control: 0.5, readiness: 0.48,
          unit_label: '13.0 师', allied_strength: 13, enemy_strength: 21.5, has_contact: true, is_naval: false,
          region_ids: ['fr_north', 'fr_paris', 'fr_normandy', 'fr_brittany', 'fr_west', 'fr_southwest', 'fr_south', 'fr_east', 'be_flanders', 'be_wallonia', 'nl_west', 'nl_east', 'lu'],
          regions_zh: '法国北部 · 巴黎 · 佛兰德斯',
          threat_level: 'critical', threat_zh: '装甲集群直插海峡 · 极危',
          pressure_zh: '德军装甲师正往海峡压，敦刻尔克窗口随时会合拢。',
          recommended_hint: '把本土的空军与预备师压到海峡一线，姿态用「死守要地」顶住装甲突破；战区没有空军时每日战力 −18%。',
          reaffirm_cooldown: 41,
          allowed_postures: [
            { id: 'defend', label: '稳守整备', enabled: true, reason: '', effect_short: '稳步恢复准备度，消耗最低' },
            { id: 'hold', label: '死守要地', enabled: true, reason: '', effect_short: '阻滞敌军推进，但每日多耗伤亡、装备与准备度' },
            { id: 'attack', label: '主动攻势', enabled: true, reason: '', effect_short: '抢夺控制权、提振国民意志，伤亡与装备消耗翻倍' },
            { id: 'retreat', label: '有序撤退', enabled: true, reason: '', effect_short: '大幅降低每日伤亡并回收准备度，代价是加速让出控制' },
          ],
        },
        {
          id: 'atlantic', name: '大西洋', posture: 'defend', commander: 'pound', strength: 12, morale: 0.7, control: 0.55, readiness: 0.55,
          unit_label: '12 支护航舰队', allied_strength: 12, enemy_strength: 26, has_contact: true, is_naval: true,
          region_ids: ['sea_western_approaches', 'sea_north_atlantic', 'sea_atlantic_north', 'sea_channel', 'sea_norwegian'],
          regions_zh: '西部航道 · 北大西洋 · 英吉利海峡',
          threat_level: 'tense', threat_zh: '狼群绞杀 · 护航缺口',
          pressure_zh: '护航舰队不到需求的一半，商船队在爱尔兰以西连遭夜袭。',
          recommended_hint: '从本土抽两支护航驱逐舰过来，姿态切「护航死守」保吨位；吨位跌破 13.5 百万吨，工厂开工率会跟着塌。',
          reaffirm_cooldown: 0,
          allowed_postures: [
            { id: 'defend', label: '分散护航', enabled: true, reason: '', effect_short: '商船队分散走：风险均摊，护航损耗最低' },
            { id: 'hold', label: '护航死守', enabled: true, reason: '', effect_short: '死保吨位：沉船减少，但护航舰准备度天天掉' },
            { id: 'attack', label: '主动猎潜', enabled: true, reason: '', effect_short: '压低 U 艇威胁与沉船，损耗翻倍' },
            { id: 'retreat', label: '收缩航线', enabled: true, reason: '', effect_short: '省护航舰损耗，但进口吨位骤降' },
          ],
        },
        {
          id: 'mediterranean', name: '地中海', posture: 'defend', commander: 'cunningham', strength: 6, morale: 0.7, control: 0.6, readiness: 0.5,
          unit_label: '6.0 师', allied_strength: 6, enemy_strength: 9.5, has_contact: true, is_naval: false,
          region_ids: ['it_north', 'it_central', 'it_south', 'gr_north', 'gr_south', 'gr_dodecanese', 'al', 'mt', 'gi', 'cy'],
          regions_zh: '意大利北部 · 希腊北部 · 马耳他',
          threat_level: 'active', threat_zh: '意军试探 · 侧翼吃紧',
          pressure_zh: '意军舰队盯着马耳他，希腊北部的补给线很薄。',
          recommended_hint: '地中海是侧翼：兵力薄时先守马耳他与希腊，别把护航抽空。',
          reaffirm_cooldown: 0,
          allowed_postures: [
            { id: 'defend', label: '稳守整备', enabled: true, reason: '', effect_short: '稳步恢复准备度，消耗最低' },
            { id: 'hold', label: '死守要地', enabled: true, reason: '', effect_short: '阻滞敌军推进，但每日多耗伤亡、装备与准备度' },
            { id: 'attack', label: '主动攻势', enabled: true, reason: '', effect_short: '抢夺控制权、提振国民意志，伤亡与装备消耗翻倍' },
            { id: 'retreat', label: '有序撤退', enabled: true, reason: '', effect_short: '大幅降低每日伤亡并回收准备度，代价是加速让出控制' },
          ],
        },
        {
          id: 'middle_east', name: '中东', posture: 'defend', commander: 'wavell', strength: 5, morale: 0.65, control: 0.6, readiness: 0.5,
          unit_label: '5.0 师', allied_strength: 5, enemy_strength: 7.5, has_contact: true, is_naval: false,
          region_ids: ['eg_nile', 'eg_canal', 'ly_west', 'ly_east', 'sy', 'pa', 'iq', 'ir', 'tr_west', 'tr_east'],
          regions_zh: '埃及尼罗河 · 的黎波里塔尼亚 · 叙利亚',
          threat_level: 'active', threat_zh: '意军沿海岸推进 · 交战',
          pressure_zh: '的黎波里塔尼亚一线我军兵力不足，苏伊士随时会被威胁。',
          recommended_hint: '中东空虚会被德意推垮：至少留 2 个预备师守住苏伊士，姿态用「死守要地」。',
          reaffirm_cooldown: 0,
          allowed_postures: [
            { id: 'defend', label: '稳守整备', enabled: true, reason: '', effect_short: '稳步恢复准备度，消耗最低' },
            { id: 'hold', label: '死守要地', enabled: true, reason: '', effect_short: '阻滞敌军推进，但每日多耗伤亡、装备与准备度' },
            { id: 'attack', label: '主动攻势', enabled: true, reason: '', effect_short: '抢夺控制权、提振国民意志，伤亡与装备消耗翻倍' },
            { id: 'retreat', label: '有序撤退', enabled: true, reason: '', effect_short: '大幅降低每日伤亡并回收准备度，代价是加速让出控制' },
          ],
        },
        {
          id: 'eastern', name: '东线', posture: 'hold', commander: 'stalin', strength: 22, morale: 0.6, control: 0.5, readiness: 0.5, foreign: true,
          unit_label: '22.0 师', allied_strength: 22, enemy_strength: 30, has_contact: true, is_naval: false,
          region_ids: ['su_russia', 'su_leningrad', 'su_smolensk', 'su_moscow', 'su_volga', 'su_caucasus', 'su_ural', 'pl_gov', 'pl_east', 'baltic', 'by', 'ua_west', 'ua_east'],
          regions_zh: '莫斯科 · 斯大林格勒与伏尔加 · 列宁格勒',
          threat_level: 'tense', threat_zh: '德军中央集团军群压境',
          pressure_zh: '东线是苏联人的战场，我们只能给建议。',
          recommended_hint: '外国战区：只能给建议，不能调兵。',
          reaffirm_cooldown: 0,
          allowed_postures: [
            { id: 'defend', label: '稳守整备', enabled: true, reason: '', effect_short: '稳步恢复准备度，消耗最低' },
            { id: 'hold', label: '死守要地', enabled: true, reason: '', effect_short: '阻滞敌军推进，但每日多耗伤亡、装备与准备度' },
            { id: 'attack', label: '主动攻势', enabled: true, reason: '', effect_short: '抢夺控制权、提振国民意志，伤亡与装备消耗翻倍' },
            { id: 'retreat', label: '有序撤退', enabled: true, reason: '', effect_short: '大幅降低每日伤亡并回收准备度，代价是加速让出控制' },
          ],
        },
      ],
      regions: [
        { id: 'uk_london', name: '伦敦', owner: 'GBR', controller: 'GBR', terrain: 'urban', vp: 50, port: 5, airbase: 5, fort: 4, infra: 5, cx: 1068.7, cy: 883.2, front: false, supply: 1 },
        { id: 'uk_southwest', name: '英格兰西南', owner: 'GBR', controller: 'GBR', terrain: 'coastal', vp: 10, port: 3, airbase: 2, fort: 2, infra: 3, cx: 997.6, cy: 880.7, front: false, supply: 1 },
        { id: 'uk_north', name: '英格兰北部', owner: 'GBR', controller: 'GBR', terrain: 'hills', vp: 20, port: 4, airbase: 3, fort: 2, infra: 4, cx: 1055.2, cy: 785, front: false, supply: 1 },
        { id: 'uk_scotland', name: '苏格兰', owner: 'GBR', controller: 'GBR', terrain: 'hills', vp: 10, port: 3, airbase: 2, fort: 2, infra: 3, cx: 1043.6, cy: 679.8, front: false, supply: 0.9 },
        { id: 'fr_north', name: '法国北部', owner: 'FRA', controller: 'GBR', terrain: 'plains', vp: 20, port: 3, airbase: 3, fort: 3, infra: 4, cx: 1118.7, cy: 953.1, front: true, supply: 0.72 },
        { id: 'fr_paris', name: '巴黎', owner: 'FRA', controller: 'FRA', terrain: 'urban', vp: 50, port: 0, airbase: 4, fort: 3, infra: 5, cx: 1102.2, cy: 995.7, front: false, supply: 0.9 },
        { id: 'fr_east', name: '法国东部', owner: 'FRA', controller: 'FRA', terrain: 'hills', vp: 10, port: 0, airbase: 2, fort: 3, infra: 3, cx: 1161.2, cy: 1033.9, front: true, supply: 0.65 },
        { id: 'fr_south', name: '法国南部', owner: 'FRA', controller: 'FRA', terrain: 'coastal', vp: 15, port: 3, airbase: 2, fort: 2, infra: 3, cx: 1134.4, cy: 1138.6, front: false, supply: 0.95 },
        { id: 'be_flanders', name: '佛兰德斯', owner: 'BEL', controller: 'GBR', terrain: 'plains', vp: 15, port: 4, airbase: 2, fort: 2, infra: 4, cx: 1159.6, cy: 922.6, front: true, supply: 0.6 },
        { id: 'nl_west', name: '荷兰西部', owner: 'NED', controller: 'GER', terrain: 'coastal', vp: 20, port: 4, airbase: 3, fort: 3, infra: 4, cx: 1184, cy: 890.9, front: true, supply: 0.45 },
        { id: 'de_berlin', name: '柏林', owner: 'GER', controller: 'GER', terrain: 'urban', vp: 50, port: 0, airbase: 4, fort: 4, infra: 5, cx: 1370.9, cy: 902.3, front: false, supply: 1 },
        { id: 'de_west', name: '莱茵-鲁尔', owner: 'GER', controller: 'GER', terrain: 'urban', vp: 30, port: 2, airbase: 3, fort: 3, infra: 5, cx: 1236.8, cy: 921.3, front: false, supply: 1 },
        { id: 'pl_gov', name: '波兰总督府', owner: 'GER', controller: 'GER', terrain: 'plains', vp: 20, port: 1, airbase: 3, fort: 2, infra: 3, cx: 1532.3, cy: 938.6, front: false, supply: 0.9 },
        { id: 'it_north', name: '意大利北部', owner: 'ITA', controller: 'ITA', terrain: 'mountains', vp: 30, port: 2, airbase: 3, fort: 3, infra: 4, cx: 1266.6, cy: 1148.3, front: false, supply: 0.9 },
        { id: 'it_south', name: '意大利南部', owner: 'ITA', controller: 'ITA', terrain: 'coastal', vp: 15, port: 4, airbase: 2, fort: 2, infra: 3, cx: 1403.6, cy: 1340.1, front: false, supply: 0.85 },
        { id: 'no_south', name: '挪威南部', owner: 'GER', controller: 'GER', terrain: 'coastal', vp: 10, port: 3, airbase: 2, fort: 2, infra: 2, cx: 1310.6, cy: 606.4, front: false, supply: 0.8 },
        { id: 'su_leningrad', name: '列宁格勒', owner: 'SOV', controller: 'SOV', terrain: 'urban', vp: 40, port: 3, airbase: 4, fort: 4, infra: 4, cx: 1750.2, cy: 627.2, front: false, supply: 0.9 },
        { id: 'su_moscow', name: '莫斯科', owner: 'SOV', controller: 'SOV', terrain: 'urban', vp: 50, port: 0, airbase: 4, fort: 4, infra: 5, cx: 1905.5, cy: 756, front: false, supply: 1 },
        { id: 'su_volga', name: '斯大林格勒与伏尔加', owner: 'SOV', controller: 'SOV', terrain: 'river', vp: 35, port: 0, airbase: 3, fort: 3, infra: 3, cx: 2065.8, cy: 875.2, front: false, supply: 0.85 },
        { id: 'su_caucasus', name: '高加索与巴库', owner: 'SOV', controller: 'SOV', terrain: 'mountains', vp: 30, port: 0, airbase: 2, fort: 3, infra: 3, cx: 2140.8, cy: 1117.5, front: false, supply: 0.8 },
        { id: 'su_ural', name: '乌拉尔工业区', owner: 'SOV', controller: 'SOV', terrain: 'hills', vp: 25, port: 0, airbase: 3, fort: 2, infra: 4, cx: 2257.8, cy: 431.9, front: false, supply: 0.95 },
        { id: 'eg_nile', name: '埃及尼罗河', owner: 'GBR', controller: 'GBR', terrain: 'desert', vp: 25, port: 4, airbase: 3, fort: 3, infra: 3, cx: 1800.5, cy: 1728.3, front: false, supply: 0.75 },
        { id: 'ly_west', name: '的黎波里塔尼亚', owner: 'ITA', controller: 'ITA', terrain: 'desert', vp: 10, port: 3, airbase: 2, fort: 2, infra: 2, cx: 1334.3, cy: 1764.4, front: true, supply: 0.6 },
        { id: 'gr_north', name: '希腊北部', owner: 'GRE', controller: 'GRE', terrain: 'mountains', vp: 15, port: 2, airbase: 2, fort: 3, infra: 2, cx: 1589.3, cy: 1358.3, front: false, supply: 0.7 },
        { id: 'tr_west', name: '土耳其西部', owner: 'TUR', controller: 'TUR', terrain: 'hills', vp: 15, port: 3, airbase: 2, fort: 2, infra: 3, cx: 1878.8, cy: 1347, front: false, supply: 0.8 },
        { id: 'es_north', name: '西班牙北部', owner: 'SPR', controller: 'SPR', terrain: 'mountains', vp: 10, port: 3, airbase: 1, fort: 2, infra: 2, cx: 876.2, cy: 1180.6, front: false, supply: 0.9 },
      ],
      units: [
        { id: 'div_1', name: '第1师', type: 'infantry', owner: 'GBR', region: 'fr_north', strength: 1, org: 0.86, exp: 0.2, theater: 'france', morale: 0.7, supply: 0.72, status: '交火中' },
        { id: 'div_2', name: '第2师', type: 'infantry', owner: 'GBR', region: 'fr_north', strength: 0.9, org: 0.78, exp: 0.25, theater: 'france', morale: 0.66, supply: 0.7, status: '交火中' },
        { id: 'div_3', name: '第3装甲旅', type: 'armored', owner: 'GBR', region: 'be_flanders', strength: 0.8, org: 0.72, exp: 0.3, theater: 'france', morale: 0.68, supply: 0.6, status: '整备中' },
        { id: 'div_4', name: '第4师', type: 'infantry', owner: 'GBR', region: 'be_flanders', strength: 1, org: 0.8, exp: 0.18, theater: 'france', morale: 0.62, supply: 0.6 },
        { id: 'div_5', name: '本土防卫第5师', type: 'infantry', owner: 'GBR', region: 'uk_london', strength: 1, org: 0.92, exp: 0.15, theater: 'home', morale: 0.8, supply: 1, status: '戒备' },
        { id: 'div_6', name: '第6师', type: 'infantry', owner: 'GBR', region: 'uk_north', strength: 1, org: 0.9, exp: 0.12, theater: 'home', morale: 0.78, supply: 1 },
        { id: 'div_7', name: '第7装甲旅', type: 'armored', owner: 'GBR', region: 'uk_southwest', strength: 0.7, org: 0.85, exp: 0.22, theater: 'home', morale: 0.75, supply: 1 },
        { id: 'air_1', name: '第11战斗机大队', type: 'air', owner: 'GBR', region: 'uk_london', strength: 1, org: 0.88, exp: 0.35, theater: 'home', morale: 0.82, supply: 1, status: '升空待命' },
        { id: 'air_2', name: '第2轰炸机大队', type: 'air', owner: 'GBR', region: 'uk_north', strength: 0.8, org: 0.8, exp: 0.2, theater: 'home', morale: 0.7, supply: 0.95 },
        { id: 'nav_1', name: '本土舰队', type: 'naval', owner: 'GBR', region: 'uk_scotland', strength: 1, org: 0.9, exp: 0.4, theater: 'atlantic', morale: 0.8, supply: 1, status: '锚泊' },
        { id: 'div_8', name: '法国第3军', type: 'infantry', owner: 'FRA', region: 'fr_paris', strength: 1.2, org: 0.7, exp: 0.15, theater: 'france', morale: 0.55, supply: 0.9 },
        { id: 'div_9', name: '法国第5军', type: 'infantry', owner: 'FRA', region: 'fr_east', strength: 1.1, org: 0.6, exp: 0.12, theater: 'france', morale: 0.5, supply: 0.65, status: '交火中' },
        { id: 'div_10', name: '德第7装甲师', type: 'armored', owner: 'GER', region: 'nl_west', strength: 1.1, org: 0.9, exp: 0.4, theater: 'france', morale: 0.85, supply: 0.8, status: '突破中' },
        { id: 'div_11', name: '德第18集团军', type: 'infantry', owner: 'GER', region: 'de_west', strength: 1.4, org: 0.88, exp: 0.3, theater: 'france', morale: 0.8, supply: 1 },
        { id: 'div_12', name: '德第4集团军', type: 'infantry', owner: 'GER', region: 'de_berlin', strength: 1.2, org: 0.9, exp: 0.28, theater: 'france', morale: 0.8, supply: 1 },
        { id: 'air_3', name: '德第2航空队', type: 'air', owner: 'GER', region: 'de_west', strength: 1.2, org: 0.86, exp: 0.35, theater: 'france', morale: 0.8, supply: 1 },
        { id: 'div_13', name: '意第10集团军', type: 'infantry', owner: 'ITA', region: 'it_north', strength: 1, org: 0.7, exp: 0.15, theater: 'mediterranean', morale: 0.6, supply: 0.9 },
        { id: 'div_14', name: '意第5集团军', type: 'infantry', owner: 'ITA', region: 'ly_west', strength: 0.9, org: 0.65, exp: 0.12, theater: 'middle_east', morale: 0.55, supply: 0.6, status: '交火中' },
        { id: 'div_15', name: '英第8集团军', type: 'infantry', owner: 'GBR', region: 'eg_nile', strength: 1.1, org: 0.8, exp: 0.25, theater: 'middle_east', morale: 0.7, supply: 0.75 },
        { id: 'div_16', name: '苏第5集团军', type: 'infantry', owner: 'SOV', region: 'su_moscow', strength: 1.5, org: 0.75, exp: 0.2, theater: 'eastern', morale: 0.65, supply: 1 },
        { id: 'div_17', name: '苏第21集团军', type: 'infantry', owner: 'SOV', region: 'su_volga', strength: 1.3, org: 0.7, exp: 0.15, theater: 'eastern', morale: 0.6, supply: 0.85 },
        { id: 'div_18', name: '苏近卫第1军', type: 'armored', owner: 'SOV', region: 'su_caucasus', strength: 1.2, org: 0.78, exp: 0.22, theater: 'eastern', morale: 0.7, supply: 0.8 },
        { id: 'div_19', name: '乌拉尔工兵旅', type: 'infantry', owner: 'SOV', region: 'su_ural', strength: 1, org: 0.8, exp: 0.1, theater: 'eastern', morale: 0.7, supply: 0.95 },
        { id: 'div_20', name: '苏第23集团军', type: 'infantry', owner: 'SOV', region: 'su_leningrad', strength: 1.2, org: 0.72, exp: 0.18, theater: 'eastern', morale: 0.62, supply: 0.9 },
        { id: 'div_21', name: '德北方集团军群', type: 'infantry', owner: 'GER', region: 'pl_gov', strength: 1.3, org: 0.85, exp: 0.3, theater: 'eastern', morale: 0.78, supply: 0.9 },
      ],
      production: [
        { id: 'inf_eq', name: '步兵装备', factories: 8, output: 12, efficiency: 0.75, stock: 5000, need: 8000 },
        { id: 'artillery', name: '火炮', factories: 4, output: 4, efficiency: 0.7, stock: 800, need: 1200 },
        { id: 'fighter', name: '战斗机', factories: 6, output: 6, efficiency: 0.8, stock: 900, need: 1200 },
        { id: 'bomber', name: '轰炸机', factories: 4, output: 3, efficiency: 0.7, stock: 500, need: 600 },
        { id: 'escort', name: '护航舰', factories: 3, output: 1.5, efficiency: 0.7, stock: 40, need: 60 },
        { id: 'merchant', name: '商船', factories: 5, output: 2, efficiency: 0.8, stock: 18.2, need: 20 },
      ],
      factories_total: 34,
      raw_eff: 0.92,
      civilian_share: 0.2,
      ration_days: 0,
      // V4 战略预备队调防沙盘（契约 1.3）
      deployment: {
        theaters: [
          { id: 'home', name: '本土', air: 12, escorts: 14, divisions: 8 },
          { id: 'france', name: '法国', air: 6, escorts: 4, divisions: 6 },
          { id: 'atlantic', name: '大西洋', air: 3, escorts: 18, divisions: 1 },
          { id: 'mediterranean', name: '地中海', air: 4, escorts: 8, divisions: 3 },
          { id: 'middle_east', name: '中东', air: 3, escorts: 0, divisions: 4 },
        ],
        in_transit: [
          { id: 'tr_1', asset: 'air', asset_zh: '战斗机中队', amount: 2, from: 'home', to: 'france', days_left: 3 },
        ],
      },
      research: {
        slots: 6,
        active: [
          { id: 'radar_chain_home', name: '本土链雷达', progress: 0.35, days_left: 40, band: '多半能成', attempts: 1, rushed: 0, note: '林德曼盯得紧，试验进度稳。' },
          { id: 'shadow_factories', name: '影子工厂', progress: 0.6, days_left: 20, band: '五五开', attempts: 1, rushed: 1, note: '被红签催办过一次：赶工容易出次品。' },
        ],
        available: [
          { id: 'magnetron', name: '磁控管', cost: 60, days: 90, band: '五五开', failed: 0, retry_in: 0, failure_note: '' },
          { id: 'jet_engine', name: '喷气发动机', cost: 80, days: 150, band: '没把握', failed: 1, retry_in: 12, failure_note: '上一次样机在台架上烧了：冶金不过关。' },
          { id: 'penicillin', name: '盘尼西林', cost: 50, days: 120, band: '多半能成', failed: 0, retry_in: 0, failure_note: '' },
          { id: 'bombe', name: '炸弹机', cost: 40, days: 60, band: '十拿九稳', failed: 0, retry_in: 0, failure_note: '' },
        ],
        completed: [],
        failed: [
          { id: 'jet_engine', name: '喷气发动机', failed: 1, note: '上一次样机在台架上烧了：冶金不过关。' },
        ],
      },
      naval: {
        tonnage: 18.2, import_need: 1.0, sinkings_week: 0.02, u_boats: 8, escorts: 40,
        convoys: [
          { id: 'HX-1', from: 'uk_liverpool', to: 'us_ny', progress: 0.4, threat: 0.3, ships: 34, escorts: 6, status: '航行中' },
          { id: 'SL-2', from: 'uk_london', to: 'es_north', progress: 0.62, threat: 0.15, ships: 21, escorts: 4, status: '航行中' },
        ],
        fleets: [
          { id: 'fl_home', name: '本土舰队', zone: 'sea_north_sea', kind: 'battleship', ships: 14, threat: 0.2, escorts: 6, status: '锚泊待命' },
          { id: 'fl_med', name: '地中海舰队', zone: 'sea_med_central', kind: 'destroyer', ships: 9, threat: 0.35, escorts: 3, status: '巡弋' },
          { id: 'fl_atl', name: '西大西洋护航群', zone: 'sea_atlantic_west', kind: 'escort', ships: 7, threat: 0.45, escorts: 7, status: '护航' },
        ],
      },
      air: { fighters: 900, bombers: 500, losses_week: 30, raids_week: 12, air_superiority: 0.6 },
      diplomacy: { usa: 35, ussr: 20, dominions: 80, free_france: 45, india: 40, eire: 15, spain: 30, turkey: 35 },
      fronts: [
        { a: 'fr_north', b: 'nl_west', attacker: 'GER', progress: 0.35, active: true },
        { a: 'fr_east', b: 'de_west', attacker: 'GER', progress: 0.2, active: true },
        { a: 'eg_nile', b: 'ly_west', attacker: 'ITA', progress: 0.15, active: true },
      ],
    },
    // 情报机构：mock 也要有真东西可拨弄——谍战行动改的就是这里的泄露风险与双面间谍
    // 一律给档位（band / steps），界面上不出现精确概率
    intel: {
      sources: [
        { id: 'bletchley', name: '布莱切利园', kind: 'sigint', note: '恩尼格玛破译组。看得越清楚，用得越狠，漏得也越快。', reliability_band: 2, trust_band: 2, funding_steps: 3, enabled: true },
        { id: 'xx', name: 'XX 委员会', kind: 'double', note: '把抓到的德国间谍反过来喂假料。', reliability_band: 1, trust_band: 2, funding_steps: 2, enabled: true },
        { id: 'soe', name: '特别行动处', kind: 'soe', note: '在敌占区点火的人。经费给够，破坏就够狠。', reliability_band: 1, trust_band: 1, funding_steps: 2, enabled: true },
      ],
      assessments: [
        { id: 'asm_1', topic: '德军主攻方向', question: '德军装甲主力是不是指向色当？', claim: '布莱切利园截获的调度电报显示，第 7 装甲师正朝阿登方向集结。', source: 'bletchley', source_name: '布莱切利园', confidence_band: 1, date: '1940-05-10', expires: '1940-05-13', days_left: 3, state: 'pending', verdict: '' },
        { id: 'asm_2', topic: '狼群航线', question: '本周 U 艇是否集中在北大西洋西侧？', claim: 'XX 委员会喂出的假船期把狼群引到了西大西洋。', source: 'xx', source_name: 'XX 委员会', confidence_band: 1, date: '1940-05-10', expires: '1940-05-14', days_left: 4, state: 'pending', verdict: '' },
      ],
      ultra_enabled: true, ultra_leak_band: 0, ultra_down_days: 0,
      double_agents: 3, double_agents_lost: 0,
      spies_caught: 4, spies_executed: 1, spies_held: 3,
      soe_steps: 2, correct_acted: 0, wrong_acted: 0, missed: 0,
      hubris_warn: false,
      // 情报正在影响战局 / 进行中的行动
      marks: [
        { theater_id: 'france', theater_name: '法国', note: '色当方向的截获电报让法国战区的防线提前收紧。', days_left: 3 },
      ],
      ops: [
        { id: 'decoy_convoy', label: '佯动护航航线', note: '假船期把狼群引向空海域，大西洋沉没在下降。', days_left: 4 },
      ],
      // 时段窗口：核实 / 采信在白天，追加经费与谍战行动在暮夜
      windows: { verify: '晨·昼', act: '晨·昼', doubt: '随时', fund: '昼·暮', spy: '暮·夜', ultra: '晨·昼·暮' },
      available: { verify: true, act: true, doubt: true, fund: true, spy: true, ultra: true },
      reasons: { verify: '', act: '', doubt: '', fund: '', spy: '', ultra: '' },
    },
    box: [
      { id: 'b1', title: '国王召见', from: '白金汉宫', date: '1940-05-10', kind: 'cable', urgent: true, requires_decision: true, scene: '1940-05-10-night', read: false, preview: '陛下请您即刻前往白金汉宫。', hours: 1 },
      { id: 'b2', title: '德军越过荷比边境', from: '陆军部', date: '1940-05-10', kind: 'report', urgent: true, requires_decision: false, scene: '', read: false, preview: '装甲纵队已越过阿登。先头部队已经出现在默兹河西岸。', body: '装甲纵队已越过阿登。先头部队已经出现在默兹河西岸。\n\n总参谋部判断：德军主力指向色当，而非北线。法国统帅部仍认为是佯攻。\n\n建议：立即命令英国远征军进入比利时境内，抢占防线。', hours: 1 },
      { id: 'b3', title: '晨间报纸摘要', from: '新闻处', date: '1940-05-10', kind: 'press', urgent: false, requires_decision: false, scene: '', read: true, preview: '《泰晤士报》主张彻底抵抗。', body: '《泰晤士报》主张彻底抵抗；《每日邮报》仍在暗示张伯伦是唯一能谈和的人。\n\n内阁办公室建议：本周内安排一次记者招待会。', hours: 1 },
      {
        id: 'b4', title: '步兵装备追加拨款', from: '军需部', date: '1940-05-10', kind: 'memo', urgent: false, requires_decision: true, scene: '', read: false,
        preview: '军需大臣请求再拨 40 万镑用于步枪与轻机枪。',
        body: '军需大臣请求再拨 40 万镑用于步枪与轻机枪。工厂已经在加班，缺的是钱和熟练工。',
        allow_action_slip: true, allow_styles: true,
        options: [
          { id: 'approve', label: '照拨', hint: '步兵装备库存会涨，资本 -3', pros: ['军方', '军需部'], cons: ['财政部', '伍德'], tone: 'bold', mood_fit: 'match', mood_fit_note: '正合心意 · 痛快解压', impact: [{ text: '步兵装备库存 +2200', dir: 'up' }, { text: '政治资本 −3', dir: 'down' }, { text: '战争支持 +1', dir: 'up' }] },
          { id: 'half', label: '只拨一半', hint: '库存涨得慢，资本 -1', pros: ['财政部'], cons: ['军方', '军需部'], tone: 'bureaucratic', mood_fit: 'neutral', mood_fit_note: '', impact: [{ text: '步兵装备库存 +1100', dir: 'up' }, { text: '政治资本 −1', dir: 'down' }] },
          { id: 'refuse', label: '驳回', hint: '军需大臣会记一笔', pros: ['财政部', '伍德'], cons: ['军方', '军需部'], tone: 'bold', mood_fit: 'match', mood_fit_note: '正合心意 · 痛快解压', impact: [{ text: '内阁团结 −0.5', dir: 'down' }, { text: '军需大臣怨气 +6', dir: 'down' }] },
        ],
        due: '1940-05-12', days_left: 2, hours: 1,
      },
      {
        id: 'b5', title: '法国战区候命训令', from: '总参谋部', date: '1940-05-10', kind: 'cable', urgent: true, requires_decision: true, scene: '', read: false,
        preview: '法国战区请求新训令：前线等一句话。',
        body: '法国战区请求新训令：德军装甲集群正往海峡压，前线等一句话。',
        allow_action_slip: true, allow_styles: true,
        options: [
          { id: 'reinforce', label: '急调防空与弹药顶住前线', hint: '把本土库存的炮弹和一队战机先塞过去，稳住战线，但财政部和本土防空司令都会骂娘。', pros: ['戈特', '前线司令'], cons: ['财政部', '本土防空'], tone: 'bold', mood_fit: 'match', mood_fit_note: '正合心意 · 痛快解压', impact: [{ text: '战区控制 +4%', dir: 'up' }, { text: '战斗机 −30', dir: 'down' }, { text: '政治资本 −2', dir: 'down' }] },
          { id: 'holdline', label: '设定要点固守线', hint: '沿阿拉斯—海峡一线掘壕死守，伤亡会涨，但装甲冲不动。', pros: ['布鲁克', '总参谋部'], cons: ['戈特'], tone: 'bureaucratic', mood_fit: 'neutral', mood_fit_note: '', impact: [{ text: '控制流失减半', dir: 'up' }, { text: '每日伤亡 +12%', dir: 'down' }, { text: '准备度 −2%', dir: 'down' }] },
          { id: 'reaffirm', label: '维持现有训令', hint: '什么都不改，让前线照旧执行。', pros: ['财政部'], cons: ['戈特', '总参谋部'], tone: 'polite', mood_fit: 'neutral', mood_fit_note: '', impact: [{ text: '不耗资源', dir: 'neutral' }], disabled: true, disabled_reason: '60 天内已重申过训令，前线需要新指令或增援' },
        ],
        due: '1940-05-12', days_left: 2, hours: 1,
      },
    ],
    // 国策：可选的带时段窗口；不在窗口里时 available 为假，reason 写明「现在不是时候」
    focuses: [
      { id: 'fight_on', name: '战斗到底', desc: '无论敦刻尔克发生什么，你都要把这场战争打下去。这是主线。', branch: 'BR01', tier: 0, days: 1, state: 1, progress: 0, excl: ['peace_probe'], window: '晨·昼', available: true, reason: '' },
      { id: 'peace_probe', name: '和平试探', desc: '让哈利法克斯去探一探墨索里尼的口风。这条路很短，也可能很长。', branch: 'BR02', tier: 0, days: 7, state: 1, progress: 0, excl: ['fight_on'], window: '暮', available: false, reason: '现在不是时候：和平试探只能在 暮' },
      { id: 'war_production', name: '战时生产', desc: '把工厂排成两班。坦克、飞机、护航舰，一切按吨位算。', branch: 'BR01', tier: 1, days: 28, state: 0, progress: 0, excl: [], window: '晨·昼', available: false, reason: '要先完成一项主线国策' },
      { id: 'women_conscription', name: '妇女征召', desc: '十九岁到四十岁的妇女进工厂、进军队、进农场。', branch: 'BR10', tier: 1, days: 35, state: 0, progress: 0, excl: [], window: '昼', available: false, reason: '要先完成一项主线国策' },
      { id: 'atlantic_first', name: '大西洋海战置于一切之上', desc: '护航舰、岸基航空兵、密码情报。船沉光了，别的都免谈。', branch: 'BR03', tier: 2, days: 35, state: 0, progress: 0, excl: ['mediterranean_first', 'bomber_first'], window: '随时', available: false, reason: '要先完成一项主线国策' },
      { id: 'mediterranean_first', name: '地中海优先', desc: '苏伊士、中东的油、意大利的软肋。帝国从这里开始。', branch: 'BR04', tier: 2, days: 35, state: 0, progress: 0, excl: ['atlantic_first', 'bomber_first'], window: '随时', available: false, reason: '要先完成一项主线国策' },
      { id: 'bomber_first', name: '轰炸优先', desc: '把炸弹扔到德国人的城市里去。代价以后再算。', branch: 'BR05', tier: 2, days: 35, state: 0, progress: 0, excl: ['atlantic_first', 'mediterranean_first'], window: '随时', available: false, reason: '要先完成一项主线国策' },
    ],
    // 外交行动：各带时段窗口与可用性
    diplo_actions: [
      { id: 'usa_convoys', name: '请求驱逐舰与护航', target: 'usa', cost: 3, cooldown: 0, locked: false, attitude: 35, window: '晨·昼', available: true, reason: '' },
      { id: 'usa_lend', name: '请求租借物资', target: 'usa', cost: 5, cooldown: 0, locked: false, attitude: 35, window: '昼', available: true, reason: '' },
      { id: 'usa_tech', name: '提议雷达技术共享', target: 'usa', cost: 4, cooldown: 0, locked: false, attitude: 35, window: '暮', available: false, reason: '现在不是时候：提议雷达技术共享只能在 暮' },
      { id: 'ussr_convoy', name: '增派北极船队', target: 'ussr', cost: 4, cooldown: 0, locked: true, attitude: 20, window: '随时', available: false, reason: '条件还不成熟' },
      { id: 'dom_consult', name: '征询自治领', target: 'dominions', cost: 2, cooldown: 0, locked: false, attitude: 80, window: '随时', available: true, reason: '' },
      { id: 'india_reform', name: '承诺战后自治', target: 'india', cost: 5, cooldown: 0, locked: false, attitude: 40, window: '昼·暮', available: true, reason: '' },
      { id: 'spain_pressure', name: '拉拢西班牙', target: 'spain', cost: 3, cooldown: 0, locked: false, attitude: 30, window: '暮·夜', available: false, reason: '现在不是时候：拉拢西班牙只能在 暮·夜' },
      { id: 'turkey_pressure', name: '拉拢土耳其', target: 'turkey', cost: 3, cooldown: 0, locked: false, attitude: 35, window: '随时', available: true, reason: '' },
    ],
    // 1945 竞选：1940 年不开；字段照给，debug start_campaign 可临时打开看窗口、可用性与说错话的风险档
    campaign: {
      active: false, days_left: 0, support: 50, target: 44, need: 62, acted_today: false, hubris: 0.18,
      windows: { broadcast: '晨·昼', tour: '昼·暮', silence: '随时' },
      available: { broadcast: true, tour: true, silence: true },
      reasons: { broadcast: '', tour: '', silence: '' },
      gaffe_band: 0,
    },
    hours_left: 3,
    hours_phase_total: 3,
    hours_used_today: 0,
    effort: 0.62,
    stall_days: 0,
    unready_days: 0,
    tempo: 1.0,
    proposal_slots: 3,
    proposal_authority: 12,
    box_pending: 3,
    box_full: false,
    crises: mockCrises(),
    desk: mockDesk(),
    proposals: [
      { id: 'prop_1', kind: 'production', title: '护航舰：3 → 5 座', sponsor: 'beaverbrook', sponsor_name: '比弗布鲁克', cost: 3, push: 52, resist: 38, days_left: 9, open: true, note: '船坞排产已排到月底，落地后大西洋护航会松一口气。' },
      { id: 'prop_2', kind: 'research', title: '本土链雷达二期', sponsor: 'lindemann', sponsor_name: '林德曼', cost: 2, push: 47, resist: 31, days_left: 6, open: true, note: '空军部与科学顾问都点了头，等落地。' },
    ],
    // ---- V4：每日红签 / 战报 / 首要生死簿 / 调防 / 内阁交易 ----
    action_slips_left: 2,
    action_slips_max: 2,
    bulletin: {
      date: '1940-05-10',
      casualties_today: 640,
      casualties_total: 14820,
      civilian_today: 35,
      civilian_total: 410,
      enemy_losses_today: 520,
      sunk_today_kt: 18,
      active_battles: [
        {
          id: 'battle_fr_north', region_id: 'fr_north', region_name: '法国北部', theater_id: 'france', theater_name: '法国',
          kind: 'land', intensity: 0.86, status_zh: '装甲突破 · 防线告急',
          attacker_name: '德第7装甲师', defender_name: '英第1师 · 法国第3军',
          allied_power: 38, axis_power: 62, progress: 38,
          allied_loss_today: '阵亡 420 人', axis_loss_today: '击毁坦克 11 辆',
          modifiers: ['制空劣势 −14%', '补给线过长 −8%'],
          note: '阿拉斯以西，第 1 师与德军装甲师正面交火。',
          interventions: [
            { id: 'air_support', label: '紧急空军支援', cost_zh: '1 小时 · 战斗机库存 −25', effect_zh: '未来 5 天该战区制空加成 +15%，压低我军伤亡', enabled: true, reason: '' },
            { id: 'rush_supply', label: '红签急运补给', cost_zh: '1 张本日办结 · 政治资本 −1', effect_zh: '立即恢复该战区准备度 +10%、稳住战线 5 天', enabled: true, reason: '' },
            { id: 'hold_order', label: '电令就地死守', cost_zh: '1 小时', effect_zh: '切换该战区为死守要地，阻滞敌军推进', enabled: true, reason: '' },
          ],
        },
        {
          id: 'battle_sea_western_approaches', region_id: 'sea_western_approaches', region_name: '西部航道', theater_id: 'atlantic', theater_name: '大西洋',
          kind: 'sea', intensity: 0.78, status_zh: '狼群绞杀 · 吨位告急',
          attacker_name: '德军大西洋 U 艇狼群', defender_name: '皇家海军西部航道护航队',
          allied_power: 42, axis_power: 58, progress: 42,
          allied_loss_today: '沉船 18 千吨', axis_loss_today: '击沉潜艇 1 艘',
          modifiers: ['护航不足 −16%', '空中巡逻缺口 −10%'],
          note: '护航舰捉襟见肘，商船队在爱尔兰以西连遭夜袭。',
          interventions: [
            { id: 'air_support', label: '紧急空军支援', cost_zh: '1 小时 · 战斗机库存 −25', effect_zh: '未来 5 天该战区制空加成 +15%，压低我军伤亡', enabled: true, reason: '' },
            { id: 'rush_supply', label: '红签急运补给', cost_zh: '1 张本日办结 · 政治资本 −1', effect_zh: '立即恢复该战区准备度 +10%、稳住战线 5 天', enabled: true, reason: '' },
            { id: 'hold_order', label: '电令就地死守', cost_zh: '1 小时', effect_zh: '切换该战区为死守要地，阻滞敌军推进', enabled: true, reason: '' },
          ],
        },
        {
          id: 'battle_uk_southeast', region_id: 'uk_southeast', region_name: '英格兰东南', theater_id: 'home', theater_name: '本土',
          kind: 'air', intensity: 0.64, status_zh: '昼间空袭 · 机场受损',
          attacker_name: '德第2航空队', defender_name: '第11战斗机大队',
          allied_power: 55, axis_power: 45, progress: 55,
          allied_loss_today: '损失战机 9 架', axis_loss_today: '击落 6 架',
          modifiers: ['雷达预警 +6%'],
          note: '多佛与肯特一线的机场遭昼间轰炸，雷达站仍在工作。',
          interventions: [
            { id: 'air_support', label: '紧急空军支援', cost_zh: '1 小时 · 战斗机库存 −25', effect_zh: '未来 5 天该战区制空加成 +15%，压低我军伤亡', enabled: true, reason: '' },
            { id: 'rush_supply', label: '红签急运补给', cost_zh: '1 张本日办结 · 政治资本 −1', effect_zh: '立即恢复该战区准备度 +10%、稳住战线 5 天', enabled: false, reason: '今天的 2 张红签已经用完' },
            { id: 'hold_order', label: '电令就地死守', cost_zh: '1 小时', effect_zh: '切换该战区为死守要地，阻滞敌军推进', enabled: true, reason: '' },
          ],
        },
      ],
      territory_changes: [
        { day: 0, date: '1940-05-10', region_id: 'nl_west', region_name: '荷兰西部', from_owner: 'NLD', to_owner: 'GER', fell: true, summary: '荷兰西部失守，鹿特丹方向的英法联军被切断了退路' },
        { day: 0, date: '1940-05-10', region_id: 'fr_north', region_name: '法国北部', from_owner: 'GER', to_owner: 'GBR', fell: false, summary: '法国北部光复：第 1 师夺回了阿拉斯以西的阵地' },
      ],
      headline_note: '昨日英军与盟军伤亡约 640 人；法国北部激战，荷兰西部已失守。',
    },
    directive: {
      title: '眼下首要：守住敦刻尔克撤退窗口',
      urgency: 'critical',
      days_left: 12,
      progress: 42,
      target: 100,
      why: '德军正把远征军往海边逼。若 12 天内拉不回撤离进度，主力会折在法兰德斯。',
      steps: [
        { label: '去地图室给法国战区下掩护 / 撤退训令', room: 'map', tab: '战区', region_id: 'fr_north' },
        { label: '调拨战斗机中队支援海峡制空', room: 'map', tab: '调防' },
        { label: '批复红盒子里的紧急战时呈文', room: 'map', tab: 'redbox' },
      ],
    },
    cabinet: {
      deals_active: [],
      deal_options: [],
    },
    phase_clock: { hour: 8, label: '晨', range: '08:00 - 12:00', day_progress: 0.25 },
    phase_summary: [
      { kind: 'box', text: '军需部递来《步兵装备追加拨款》，等你批示。' },
      { kind: 'war', text: '法国北部一线：我军与德军装甲师在阿拉斯以西接触。' },
      { kind: 'mind', text: '昨夜睡了 7 小时，睡眠债 1.5 小时。' },
    ],
    scene: null,
    diary: [
      { date: '1940-05-10', text: '德军入侵低地国家。张伯伦辞职。国王召见丘吉尔。哈利法克斯在外交部说法国人完了。' },
    ],
    toasts: [],
    endings: { current: null, list: [{ id: 'victory', title: '胜利者', unlocked: false }] },
  };
  // 治疗项：先挂上时段窗口，再按窗口重算一遍可用性（不在窗口里的写明「现在不是时候」）
  state.mind.treatments = fallbackTreatments(state).map((t) => ({ ...t, window: TREATMENT_WINDOW[t.id] }));
  state.mind.treatments = fallbackTreatments(state);
  // V4：把红签 / 战报 / 生死簿 / 调防 / 交易 / 奇谋 / 性格共振一次性补齐
  normalizeV4State(state);
  return state;
}
