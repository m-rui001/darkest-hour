// 查特韦尔的互动兜底：后端给了 person.actions 就用后端的；没给（或旧存档）时按家人 / 人物线给一套默认动作，
// 并在这里把"小时不够 / 资本不够 / 冷却中 / 亲密度不够"这些门槛算出来，界面直接可点可解释。
import type { InviteOdds, Person, PersonAction, State } from '../types';
import { isDeceased, isUnborn, lifeOf } from './people';

/** 家人 id 清单（与后端契约 2.4 一致） */
export const FAMILY_IDS = ['clementine', 'mary', 'sarah', 'randolph', 'diana', 'winston_jr', 'marigold'];

/** 是否家人：后端 is_family 优先，其次按 id，最后按称谓猜。 */
export function isFamily(p: Person): boolean {
  if (typeof p.is_family === 'boolean') return p.is_family;
  if (FAMILY_IDS.includes(p.id)) return true;
  return /妻|女|子|父|母|孙|媳|婿/.test(p.role);
}

const FAMILY_ACTIONS: PersonAction[] = [
  { id: 'dine', label: '共进晚餐', hint: '抽出 1 小时同桌吃饭。缓解疲倦与孤独，增进家庭和睦。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
  { id: 'letter', label: '亲笔写信', hint: '写一封亲笔信，或打一通电话。人在哪里都寄得到。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
  { id: 'confide', label: '倾诉烦忧', hint: '把心里的重担说出来。低落会退一点，对方会替你担心。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
  { id: 'chartwell_time', label: '查特韦尔散步', hint: '回查特韦尔砌墙、在园子里走走。大幅减压。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
];

const ROUTE_ACTIONS: PersonAction[] = [
  { id: 'summon', label: '召见私谈', hint: '关起门谈一刻钟。提升信任，或缓和怨气。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
  { id: 'note', label: '手写便笺', hint: '写一张便笺让人送去。维持联系，微调敬重。', hours: 1, cost_cap: 0, cooldown_left: 0, available: true },
  { id: 'dinner', label: '私下邀宴', hint: '在唐宁街请他吃一顿饭。显著降怨气、升亲密。', hours: 1, cost_cap: 2, cooldown_left: 0, available: true, invite: true },
];

/** 默认动作里哪些是邀约（对方可以婉拒）：只有旧后端 / 旧档的兜底动作才需要这里判定。 */
const INVITE_IDS = new Set(['dinner', 'dine']);

/** 这项动作是不是邀约：后端 invite 优先；没给就按兜底动作 id 猜。 */
export function isInvite(a: PersonAction): boolean {
  return typeof a.invite === 'boolean' ? a.invite : INVITE_IDS.has(a.id);
}

/** 按关系推一个人会不会接受邀约（只是大致把握；后端没给 odds 时的兜底）。 */
export function deriveInviteOdds(p: Person): InviteOdds {
  if (p.intimacy >= 70 && p.resentment < 15) return '十拿九稳';
  const score = p.trust + p.intimacy * 0.5 - p.resentment;
  if (score >= 95) return '多半会来';
  if (score >= 65) return '没把握';
  return '多半碰壁';
}

/** 邀约会不会被接受：后端 odds 优先；没给就按关系推一个档位词。 */
export function inviteOddsOf(a: PersonAction, p: Person): InviteOdds {
  return typeof a.odds === 'string' && a.odds.trim() ? (a.odds as InviteOdds) : deriveInviteOdds(p);
}

/** 默认冷却（天）：与契约 2.4 的约定一致 */
export const ACTION_COOLDOWN: Record<string, number> = {
  dine: 3, letter: 3, confide: 5, chartwell_time: 7,
  summon: 5, note: 4, dinner: 10,
};

/** 当面动作：外国政要一律不可用。 */
const IN_PERSON = new Set(['summon', 'dinner', 'dine', 'chartwell_time']);

/** 把门槛算进动作里：不可用的要写清原因，界面直接显示。 */
function gate(a: PersonAction, p: Person, s: State | null): PersonAction {
  const out: PersonAction = { ...a };
  if (out.available === undefined) out.available = true;
  const hoursLeft = s?.hours_left ?? 0;
  const cap = s?.headline.political_capital ?? 0;
  let reason = out.reason ?? '';
  // 后端已经判定不可用（冷却、时段窗口……）：原样保留后端的理由，不再往下编。
  if (!out.available) {
    out.reason = reason || '现在做不了';
    return out;
  }
  // 外国政要：没有传召、邀宴、同席这一说，只能书面往来，且需信任门槛。
  if (lifeOf(p).foreign === true) {
    if (IN_PERSON.has(out.id)) {
      out.available = false;
      reason = reason || '对方是外国政要，不在传召范围内，只能以书面往来';
    } else if (out.id === 'note' || out.id === 'letter') {
      const need = out.id === 'note' ? 40 : 30;
      if (p.trust < need) {
        out.available = false;
        reason = reason || `关系尚浅，冒昧去信恐失分寸（信任需 ${need}）`;
      }
    }
  }
  if (out.available && out.cooldown_left > 0) {
    out.available = false;
    reason = reason || `还要等 ${out.cooldown_left} 天`;
  }
  if (out.available && out.id === 'confide' && p.id !== 'clementine' && p.intimacy < 55) {
    out.available = false;
    reason = reason || `亲密 ${Math.round(p.intimacy)}：还不到能说心事的时候（需 55）`;
  }
  if (out.available && out.hours > hoursLeft) {
    out.available = false;
    reason = reason || `这一段只剩 ${hoursLeft} 小时`;
  }
  if (out.available && out.cost_cap > cap) {
    out.available = false;
    reason = reason || `要 ${out.cost_cap} 点政治资本，现在只有 ${Math.round(cap)}`;
  }
  out.reason = reason;
  return out;
}

/** 旧后端 / 旧档没给 actions 时的默认动作（每次给一份新拷贝）。 */
export function defaultActionsOf(p: Person): PersonAction[] {
  return (isFamily(p) ? FAMILY_ACTIONS : ROUTE_ACTIONS).map((a) => ({ ...a }));
}

/** 这个人现在能做的动作（已带门槛与原因）。 */
export function actionsOf(p: Person, s: State | null): PersonAction[] {
  // 已逝者与未出生者：没有任何互动可言。
  if (isDeceased(p) || isUnborn(p)) return [];
  const from = p.actions;
  if (from && from.length) return from.map((a) => gate(a, p, s));
  return defaultActionsOf(p).map((a) => gate(a, p, s));
}

export interface PetDef { id: string; name: string; zh: string; note: string; art: string }

/** 三只宠物：鲁弗斯（贵宾犬）、纳尔逊（黑猫）、托比（看家狗）。 */
export const PETS: PetDef[] = [
  {
    id: 'rufus', name: '鲁弗斯', zh: '贵宾犬',
    note: '棕色的卷毛，丘吉尔在海军部时的老伙计。它比大多数阁员更早听出主人声音里的火气。',
    art: `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 48" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M18 34c-3-4-3-11 1-15 3-3 8-4 12-3 4-2 9-1 12 3 3 4 3 11 0 15"/><path d="M18 34c2 4 7 6 13 6s11-2 13-6"/><path d="M19 19c-4-2-6 1-5 5 1 3 3 4 5 3M43 19c4-2 6 1 5 5-1 3-3 4-5 3"/><circle cx="26" cy="24" r="1.4" fill="currentColor"/><circle cx="36" cy="24" r="1.4" fill="currentColor"/><path d="M29 29c1.4 1.2 2.6 1.2 4 0M31 30.5v2.2"/><path d="M22 14c2-4 6-6 9-6s7 2 9 6"/></svg>`,
  },
  {
    id: 'nelson', name: '纳尔逊', zh: '猫',
    note: '海军部养的黑猫。丘吉尔任海军大臣时，常在会议桌上睡着，谁也不敢挪它。',
    art: `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 48" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M20 40c-4-3-6-8-6-13 0-6 3-10 6-12l1-8 6 5c3-1 7-1 10 0l6-5 1 8c3 2 6 6 6 12 0 5-2 10-6 13"/><path d="M20 40c3 2 7 3 12 3s9-1 12-3"/><circle cx="26" cy="24" r="1.4" fill="currentColor"/><circle cx="38" cy="24" r="1.4" fill="currentColor"/><path d="M30 29c1 1 3 1 4 0M32 30v1.6M27 32c-2 1-4 1-6 0M37 32c2 1 4 1 6 0"/><path d="M50 36c5 0 8-3 8-7"/></svg>`,
  },
  {
    id: 'toby', name: '托比', zh: '犬',
    note: '查特韦尔的看家狗。它记得每个孩子的脚步声，也记得哪个周末你没有回来。',
    art: `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 48" fill="none" stroke="currentColor" stroke-width="1.5" stroke-linecap="round" stroke-linejoin="round"><path d="M12 34c0-9 5-15 13-16 3-4 9-5 13-2l10-1-3 7c3 3 4 7 4 12"/><path d="M12 34c0 4 3 6 8 6h26c4 0 6-2 6-6"/><path d="M25 18c-4-1-7 2-7 7M38 15c3 0 5 2 6 5"/><circle cx="33" cy="22" r="1.4" fill="currentColor"/><path d="M44 24c1.5 1.2 3 1.2 4.4 0M12 30c-4 1-6-1-6-4"/></svg>`,
  },
];

/** 宠物互动后的温和反馈（后端返回 toast 时优先用后端的）。 */
export const PET_REPLY: Record<string, string[]> = {
  rufus: ['鲁弗斯把下巴搁在你靴子上，尾巴在地板上扫了两下。', '鲁弗斯跟着你绕过书桌，又绕回来。'],
  nelson: ['纳尔逊在海军部的旧文件上踩了两个爪印，谁也没去擦。', '纳尔逊看了你一眼，继续睡。'],
  toby: ['托比叼来一只旧手套，放在你脚边，等你扔。', '托比把头搁在你膝头，耳朵抖了一下。'],
};
