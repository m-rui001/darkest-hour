import type { Command, DeskAction, Gambit, InspectTarget, SpeechTone, SpyOp, State } from '../types';
import { store } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import {
  INSPECT_TARGETS, LEAK_BAND_ZH, LEAK_LEVEL, SPEECH_TONES, SPY_OPS, deskOf, gambitGateOpen, gambitGateReason, gambitsOf,
  intelGateOf, isElevated, leakBandOf, riskToneOf, windowChip,
} from '../util/v2';

type DeskKind = 'speech' | 'inspect' | 'spy' | 'gambit';
type Feedback = { tone: 'good' | 'bad'; text: string };

let busy: string | null = null;
let seq = 0;
const feedback = new Map<DeskKind, Feedback>();

export function primeDeskSeq(): number {
  return seq;
}

function cooldownText(kind: DeskKind, days: number): string {
  if (days > 0) return `冷却 ${days} 天`;
  return kind === 'speech' ? '演说台可用' : kind === 'inspect' ? '视察台可用' : kind === 'gambit' ? '奇谋可发动' : '谍战台可用';
}

function blockedReason(s: State, action: DeskAction, cooldown: number, kind: DeskKind): string | undefined {
  if (cooldown > 0) return `还要冷却 ${cooldown} 天`;
  if (kind === 'spy' && !s.intel) return '情报机构还没有建立';
  // 后端说不行就原样亮出后端的理由（含「现在不是时候」），不自己编。
  if (!action.available) return action.reason || '现在做不了';
  if (kind === 'spy' && !intelGateOf(s.intel, 'spy').available) return intelGateOf(s.intel, 'spy').reason || '现在做不了';
  if ((s.hours_left ?? 0) < action.hours) return `这一段只剩 ${s.hours_left ?? 0} 小时，要 ${action.hours} 小时`;
  if (s.headline.political_capital < action.cost_cap) return `要 ${action.cost_cap} 点政权资本，现在不够`;
  return undefined;
}

function commandFor(kind: DeskKind, action: DeskAction): Command | null {
  if (kind === 'speech' && SPEECH_TONES.includes(action.id as SpeechTone)) return { cmd: 'pm_speech', tone: action.id as SpeechTone };
  if (kind === 'inspect' && INSPECT_TARGETS.includes(action.id as InspectTarget)) return { cmd: 'pm_inspect', target: action.id as InspectTarget };
  if (kind === 'spy' && SPY_OPS.includes(action.id as SpyOp)) return { cmd: 'spy_op', op: action.id as SpyOp };
  return null;
}

async function run(kind: DeskKind, action: DeskAction, command: Command): Promise<void> {
  busy = `${kind}:${action.id}`;
  feedback.delete(kind);
  seq++;
  store.emit();
  const ok = await store.send(command);
  busy = null;
  feedback.set(kind, {
    tone: ok ? 'good' : 'bad',
    text: ok
      ? `${action.label}已经落地，${kind === 'speech' ? '演说台冷却 7 天' : kind === 'inspect' ? '视察台冷却 5 天' : '谍战台冷却 6 天'}。`
      : `${action.label}没有落地：时间、资本、冷却或当前战局条件不满足。`,
  });
  seq++;
  store.emit();
}

function actionCard(s: State, kind: DeskKind, action: DeskAction, cooldown: number): HTMLElement {
  const command = commandFor(kind, action);
  const reason = command ? blockedReason(s, action, cooldown, kind) : '当前版本不认识这项指令';
  const key = `${kind}:${action.id}`;
  const waiting = busy === key;
  const elevated = kind === 'speech' && isElevated(s.mind.episode);
  const tone = riskToneOf(action.risk);
  return h(
    'article.deskcard',
    { dataset: { kind, tone }, class: reason ? 'is-blocked' : undefined },
    h('div.deskcard__head', null,
      h('span.deskcard__icon', null, icon(kind === 'speech' ? 'speech' : kind === 'inspect' ? 'inspect' : 'spy')),
      h('h4.deskcard__title', null, action.label),
      kind === 'speech' && elevated ? h('span.deskcard__boost', null, '轻躁狂 +30%') : null),
    h('p.deskcard__hint.t-kai', null, action.hint || '这件事值得我亲自拿主意。'),
    h('div.deskcard__chips', null,
      h('span.deskcard__chip.t-num', null, icon('clock'), `${action.hours} 小时`),
      h('span.deskcard__chip.t-num', null, action.cost_cap > 0 ? `资本 ${action.cost_cap}` : '不耗资本'),
      action.energy_cost ? h('span.deskcard__chip.t-num', null, `精力 −${action.energy_cost}%`) : null,
      windowChip(action.window, s.time.phase),
      action.risk ? h('span.deskcard__risk', { dataset: { tone } }, action.risk) : null),
    action.effect ? h('p.deskcard__effect', null, h('b', null, kind === 'spy' ? '预期：' : '预期提振：'), action.effect) : null,
    h('button.btn.btn--sm.deskcard__go', {
      type: 'button',
      class: kind === 'spy' ? 'btn--red' : 'btn--brass',
      disabled: !!reason || !!busy,
      'aria-busy': waiting ? 'true' : undefined,
      title: reason || (kind === 'speech' ? '发表这次演说' : kind === 'inspect' ? '立即动身视察' : '批准这项欺骗行动'),
      onClick: () => { if (command) void run(kind, action, command); },
    }, waiting ? '正在执行……' : reason ? '暂不可用' : kind === 'speech' ? '发表演说' : kind === 'inspect' ? '突击视察' : '启动行动'),
    reason ? h('p.deskcard__reason', null, reason) : null,
  );
}

// ---- 丘吉尔奇谋（契约 1.5）：轻躁狂 / 高激活时解锁的高风险高回报历史奇招 ----

let gambitBusy: string | null = null;

async function launchGambit(g: Gambit): Promise<void> {
  gambitBusy = `gambit:${g.id}`;
  feedback.delete('gambit');
  seq++;
  store.emit();
  const ok = await store.send({ cmd: 'launch_gambit', id: g.id });
  gambitBusy = null;
  feedback.set('gambit', {
    tone: ok ? 'good' : 'bad',
    text: ok
      ? `「${g.title}」已经发动。成不成看战报与日记——参谋长与第一海务大臣已经在骂人了。`
      : `「${g.title}」没能发动：门槛、时间或资本不满足。`,
  });
  seq++;
  store.emit();
}

function gambitCard(s: State, g: Gambit): HTMLElement {
  const key = `gambit:${g.id}`;
  const waiting = gambitBusy === key;
  const hoursLeft = s.hours_left ?? 0;
  const cap = s.headline.political_capital;
  const gate = gambitGateOpen(s.mind);
  const why = !g.available
    ? (g.reason || gambitGateReason(s.mind) || '现在发动不了')
    : hoursLeft < g.hours
      ? `这一段只剩 ${hoursLeft} 小时，要 ${g.hours} 小时`
      : cap < g.capital
        ? `要 ${g.capital} 点政权资本，现在不够`
        : '';
  return h(
    'article.gambit',
    { dataset: { open: String(gate && !why) } },
    h('div.gambit__head', null,
      h('span.gambit__icon', null, icon('decision')),
      h('h4.gambit__title', null, g.title),
      g.cooldown_left && g.cooldown_left > 0 ? h('span.gambit__cd.t-num', null, `冷却 ${g.cooldown_left} 天`) : null),
    h('p.gambit__desc.t-kai', null, g.desc),
    h('div.gambit__chips', null,
      h('span.gambit__chip.t-num', null, icon('clock'), `${g.hours} 小时`),
      h('span.gambit__chip.t-num', null, `资本 ${g.capital}`),
      h('span.gambit__chip.t-num', null, `冷却 ${g.cooldown_days} 天`),
      windowChip(g.window, s.time.phase)),
    g.reward_note ? h('p.gambit__reward', null, h('b', null, '回报：'), g.reward_note) : null,
    g.risk_note ? h('p.gambit__risk', null, h('b', null, '代价：'), g.risk_note) : null,
    h('button.btn.btn--sm.btn--red.gambit__go', {
      type: 'button',
      disabled: !!why || !!gambitBusy,
      'aria-busy': waiting ? 'true' : undefined,
      title: why || '发动这项奇谋',
      onClick: () => void launchGambit(g),
    }, waiting ? '正在发动……' : why ? '暂不可用' : '发动奇谋'),
    why ? h('p.gambit__why', null, why) : null,
  );
}

function feedbackBar(kind: DeskKind): HTMLElement | null {
  const item = feedback.get(kind);
  return item ? h('div.deskfeedback', { dataset: { tone: item.tone }, role: 'status', 'aria-live': 'polite' }, item.text) : null;
}

function cooldownChip(kind: DeskKind, days: number, iconName: string): HTMLElement {
  return h('span.pmcooldown', { dataset: { ready: days <= 0 ? 'true' : 'false' } }, h('span.pmcooldown__icon', null, icon(iconName)), cooldownText(kind, days));
}

export function primeDeskPanel(s: State): HTMLElement {
  const desk = deskOf(s);
  const elevated = isElevated(s.mind.episode);
  return h(
    'div.pmdesk',
    null,
    h('div.pmdesk__intro', null,
      h('p.t-kai', null, '有些事不能等大臣们把呈文递上来。话筒、视察路线和密码钥匙，都得握在我自己手里。'),
      h('div.pmdesk__budget', null,
        h('span.t-num', null, `本段 ${s.hours_left ?? 0} 小时`),
        h('span.t-num', null, `资本 ${Math.round(s.headline.political_capital)}`),
        elevated ? h('span.pmdesk__mania', null, '轻躁狂：演说威力 +30%') : null)),
    h('div.pmdesk__cooldowns', null,
      cooldownChip('speech', desk.speech_cd, 'speech'),
      cooldownChip('inspect', desk.inspect_cd, 'inspect')),
    h('section.pmgroup', null,
      h('header.pmgroup__head', null, h('span.pmgroup__icon', null, icon('speech')), h('h3', null, '战时演说台'), h('span.pmgroup__note', null, '冷却 7 天')),
      feedbackBar('speech'),
      h('div.pmgroup__grid', null, desk.speeches.map((a) => actionCard(s, 'speech', a, desk.speech_cd)))),
    h('section.pmgroup', null,
      h('header.pmgroup__head', null, h('span.pmgroup__icon', null, icon('inspect')), h('h3', null, '突击视察台'), h('span.pmgroup__note', null, '冷却 5 天')),
      feedbackBar('inspect'),
      h('div.pmgroup__grid', null, desk.inspections.map((a) => actionCard(s, 'inspect', a, desk.inspect_cd)))),
    h('section.pmgroup.pmgroup--gambits', { dataset: { open: String(gambitGateOpen(s.mind)) } },
      h('header.pmgroup__head', null,
        h('span.pmgroup__icon', null, icon('decision')),
        h('h3', null, '丘吉尔奇谋'),
        h('span.pmgroup__note', null, gambitGateOpen(s.mind) ? '轻躁狂解锁 · 高风险高回报' : '需轻躁狂 / 激活度 ≥ 72%')),
      h('p.pmgroup__lede.t-kai', null, gambitGateOpen(s.mind)
        ? '血往头上涌的时候，我总能想出别人不敢想的招。成一次抵十次，砸了就成全世界的笑柄。'
        : `这些念头只在血往头上涌的时候才冒得出来。${gambitGateReason(s.mind)}`),
      feedbackBar('gambit'),
      h('div.pmgroup__grid', null, gambitsOf(s).map((g) => gambitCard(s, g)))),
  );
}

export function spyOpsPanel(s: State): HTMLElement {
  const desk = deskOf(s);
  const leak = leakBandOf(s.intel);
  const spyGate = intelGateOf(s.intel, 'spy');
  return h(
    'section.spyops',
    null,
    h('header.spyops__head', null,
      h('span.spyops__icon', null, icon('spy')),
      h('div.spyops__titles', null, h('h3', null, 'XX 双面间谍欺骗行动'), h('p.t-kai', null, '真话只说一半，假话要说得比真的还真。')),
      h('span.spyops__leak', { dataset: { tone: LEAK_LEVEL[leak] }, title: '密码破译暴露的风险' }, `Ultra 泄露风险 ${LEAK_BAND_ZH[leak]}`)),
    h('div.spyops__status', null,
      cooldownChip('spy', desk.spy_cd, 'spy'),
      windowChip(spyGate.window, s.time.phase),
      h('span.t-num', null, `双面间谍 ${s.intel?.double_agents ?? 0} 名`)),
    !spyGate.available && spyGate.reason ? h('p.deskcard__reason', null, spyGate.reason) : null,
    feedbackBar('spy'),
    h('div.spyops__grid', null, desk.spy_ops.map((a) => actionCard(s, 'spy', a, desk.spy_cd))),
  );
}
