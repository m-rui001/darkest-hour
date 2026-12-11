// 内阁：政治面板。七条支柱量表、政权资本、派系、内阁名录、内阁纪要、战后愿景。
import type { CabinetAction, CabinetPost, FactionLedger, Person, Phase, State } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h, type Child } from '../dom';
import { icon } from '../ui/icons';
import { STAT_ZH, modChip, modLines, modSig, modsOf } from '../util/modifiers';
import { levelOf, type Level } from '../util/format';
import { portrait, stageZh } from '../util/people';
import { feelBadge, openPersonSheet } from '../ui/personSheet';
import { DEAL_DAYS, DEAL_MAX_ACTIVE, cabinetOf, feelOf, windowChip } from '../util/v2';

const PILLARS: { key: keyof State['politics']; zh: string; hint: string }[] = [
  { key: 'cabinet_unity', zh: '内阁团结', hint: '阁员是否还愿意跟着你走。' },
  { key: 'commons', zh: '下院支持', hint: '多数席位与后座议员的耐心。' },
  { key: 'press', zh: '媒体', hint: '报纸的社论与头条。' },
  { key: 'public', zh: '公众', hint: '街头、工厂与广播听众。' },
  { key: 'crown', zh: '国王信任', hint: '白金汉宫对你的倚重。' },
  { key: 'generals', zh: '将领信任', hint: '总参谋部是否服你。' },
  { key: 'whitehall', zh: '白厅信任', hint: '官僚机器的配合程度。' },
];

const CABINET_ROLE = /大臣|首相|枢密院议长|领袖/;
/** 外国政要不是英国内阁成员，不进名录 */
const NOT_CABINET = new Set(['hitler', 'mussolini', 'goring', 'stalin', 'molotov', 'zhukov', 'vasilevsky', 'chuikov', 'tojo', 'yamashita', 'yamamoto', 'donitz', 'raeder', 'kesselring', 'goebbels', 'rommel', 'chiang', 'gandhi', 'nehru', 'curtin', 'darlan', 'giraud', 'badoglio', 'roosevelt', 'eisenhower', 'marshall', 'king', 'nimitz', 'arnold', 'stilwell', 'macarthur', 'harriman', 'hopkins', 'maitland_wilson', 'spaatz', 'sikorski', 'mikolajczyk', 'benes', 'linlithgow']);

/** 会话内的上一次读数：用于趋势箭头（后端未提供历史）。 */
const prevPillars: Partial<Record<string, number>> = {};

function trendOf(key: string, v: number): { dir: 'up' | 'down' | 'flat'; delta: number | null } {
  const p = prevPillars[key];
  prevPillars[key] = v;
  if (p === undefined || Math.abs(p - v) < 0.05) return { dir: 'flat', delta: p === undefined ? null : 0 };
  return { dir: v > p ? 'up' : 'down', delta: v - p };
}

function sec(title: string, ico: string, note: string | null, cls: string, ...body: Child[]): HTMLElement {
  return h(
    'section.cpanel',
    { class: cls },
    h('header.cpanel__head', null,
      h('span.cpanel__icon', null, icon(ico)),
      h('h3.cpanel__title', null, title),
      note ? h('span.cpanel__note', null, note) : null),
    h('div.cpanel__body', null, body),
  );
}

function meter(v: number, level: Level | string): HTMLElement {
  return h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, v))}%` }));
}

function pillarRow(s: State): HTMLElement {
  return h(
    'div.pillars',
    null,
    PILLARS.map((p) => {
      const v = Number(s.politics[p.key] ?? 0);
      const level = levelOf(v);
      const t = trendOf(p.key, v);
      const mods = modsOf(s, p.key);
      const tip = mods.length ? `${p.hint}\n\n正在生效的修正：\n${modLines(mods).join('\n')}` : p.hint;
      return h(
        'div.pillar',
        { dataset: { level }, title: tip },
        h('div.pillar__top', null,
          h('span.pillar__k', null, p.zh),
          modChip(mods, 'pillar__mod'),
          h('span.pillar__trend', { dataset: { dir: t.dir }, 'aria-hidden': 'true' }, t.dir === 'up' ? '▲' : t.dir === 'down' ? '▼' : '—')),
        h('div.pillar__v.t-num', null, String(Math.round(v))),
        meter(v, level),
      );
    }),
  );
}

/** 当前修正：每一笔临时后果的来源、数值与剩余天数（Vic3 的 decaying modifier 提示） */
function modifiersBlock(s: State): HTMLElement | null {
  const all = s.modifiers ?? [];
  if (!all.length) return null;
  const rows = all.map((m) => {
    const pct = Math.max(0, Math.min(100, (m.days_left / Math.max(1, m.days_total)) * 100));
    return h('div.modrow',
      null,
      h('span.modrow__src', null, m.source || '未署名'),
      h('span.modrow__stat', null, STAT_ZH[m.key] ?? m.key),
      h('b.modrow__v.t-num', { class: m.value > 0 ? 'is-up' : 'is-down' }, `${m.value > 0 ? '+' : ''}${Math.round(m.value * 10) / 10}`),
      h('span.modrow__days.t-num', null, `还剩 ${m.days_left} 天`),
      h('span.modrow__bar', null, h('i', { style: `width:${pct}%` })));
  });
  return sec('当前修正', 'clock', `${all.length} 项`, 'cpanel--mods', h('div.modrows', null, rows));
}

function capitalBlock(s: State): HTMLElement {
  const cap = s.headline.political_capital;
  const opp = s.politics.opposition_threat;
  const oppLevel = levelOf(100 - opp);
  return sec('政权资本', 'cabinet', null, 'cpanel--capital',
    h('div.capital', null,
      h('div.capital__big', null,
        h('span.capital__num.t-num', null, String(Math.round(cap))),
        h('span.capital__unit', null, '点'),
        h('span.capital__label', null, '可动用')),
      h('div.capital__opp', null,
        h('div.capital__opp-top', null,
          h('span', null, '反对派威胁'),
          h('b.t-num', { class: `v-${oppLevel}` }, String(Math.round(opp)))),
        meter(opp, oppLevel))));
}

const LEGIT_TIER_ZH = ['濒临瓦解', '勉强维持', '争议', '团结', '同仇敌忾'];
const LEGIT_TIER_HINT = [
  '内阁濒临瓦解：推不动任何国策，阁员可能辞职。',
  '勉强维持：国策耗时 +50%。',
  '争议：国策按正常耗时推进。',
  '团结：国策耗时 −10%。',
  '同仇敌忾：国策耗时 −25%。',
];
const FACTION_TIER_ZH = ['敌对', '不满', '中立', '支持', '忠诚'];

function legitimacyBlock(s: State): HTMLElement {
  const p = s.politics;
  const leg = p.legitimacy ?? 0;
  const tier = p.legitimacy_tier ?? 2;
  const cov = p.legitimacy_coverage ?? 0;
  const excess = p.legitimacy_excess ?? 0;
  const spread = p.legitimacy_spread ?? 0;
  const appr = p.legitimacy_approval ?? 50;
  const level = tier <= 1 ? 'bad' : tier === 2 ? 'warn' : 'ok';
  const row = (k: string, v: string, hint: string): HTMLElement =>
    h('div.legit__row', { title: hint }, h('span.legit__k', null, k), h('b.t-num', null, v));
  return sec('内阁合法性', 'cabinet', LEGIT_TIER_ZH[tier] ?? '', 'cpanel--legit',
    h('div.legit', null,
      h('div.legit__big', null,
        h('span.legit__num.t-num', { class: `v-${level}` }, String(Math.round(leg))),
        h('span.legit__unit', null, '/ 100'),
        h('span.legit__tier', { class: `v-${level}`, title: LEGIT_TIER_HINT[tier] ?? '' }, LEGIT_TIER_ZH[tier] ?? '')),
      meter(leg, level),
      h('div.legit__scale', null, ['25', '50', '75', '90'].map((t) => h('span', null, t))),
      h('div.legit__rows', null,
        row('席位覆盖', `+${Math.round(0.4 * cov)}`, `内阁里各党派占下院席位 ${Math.round(cov)}%（×0.4）。`),
        row('军人入阁', `−${5 * excess}`, `每有一位军人入阁 −5；现在 ${excess} 位。`),
        row('最大路线分歧', `−${6 * spread}`, `对德态度 / 财政 / 帝国三条路线里，阁员立场差最大的一条（差值 ${spread} × 6）。`),
        row('派系好感', `${0.2 * (appr - 50) >= 0 ? '+' : ''}${(0.2 * (appr - 50)).toFixed(1)}`, `四个派系平均好感 ${Math.round(appr)}（偏离 50 的部分 ×0.2）。`),
        row('国策耗时', `×${(p.focus_mult ?? 1).toFixed(2)}`, '合法性档位决定国策要推进多少天。'))));
}

function ledgerCards(s: State): HTMLElement {
  const list: FactionLedger[] = s.politics.faction_ledgers ?? [];
  if (!list.length) return factionCards(s);
  return sec('派系好感', 'press', `${list.length} 派`, 'cpanel--factions',
    h('div.factions', null,
      list.map((f) => {
        const level = f.tier <= 1 ? 'bad' : f.tier === 2 ? 'warn' : 'ok';
        const details = h('details.faction__ledger', null,
          h('summary', null, f.ledger.length ? `记录 ${f.ledger.length} 条` : '记录为空'),
          f.ledger.length
            ? h('ul', null, f.ledger.map((e) =>
              h('li', null,
                h('span.faction__led-k', null, e.label),
                h('b.t-num', { class: e.value >= 0 ? 'v-ok' : 'v-bad' }, `${e.value >= 0 ? '+' : ''}${e.value}`),
                h('span.faction__led-w', null, e.weeks_left < 0 ? '长期' : `还有 ${e.weeks_left} 周`))))
            : h('p.cpanel__empty.t-kai', null, '还没有哪件事得罪或取悦过他们。'));
        return h('article.faction', { dataset: { hostile: String(f.tier === 0) }, title: f.desc },
          h('div.faction__top', null,
            h('span.faction__name', null, f.name),
            h('span.chip', { class: `chip--${level}` }, FACTION_TIER_ZH[f.tier] ?? '中立'),
            h('span.faction__seat.t-num', { title: '下院席位占比' }, `${Math.round(f.weight)}%`)),
          h('div.faction__bar', null,
            h('span.t-label', null, '好感'),
            meter(f.approval, level),
            h('b.t-num', null, f.approval.toFixed(0))),
          details);
      })));
}

function stanceTag(p: CabinetPost, axes: { id: string; name: string; lo: string; hi: string }[]): HTMLElement {
  const chips: HTMLElement[] = [];
  const full: string[] = [];
  for (const ax of axes) {
    const v = p.stance[ax.id];
    if (v === undefined || v === 0) continue;
    full.push(`${ax.name}：${v < 0 ? ax.lo : ax.hi}（${Math.abs(v)}）`);
    chips.push(h('i', { title: `${ax.name}：${v < 0 ? ax.lo : ax.hi}` }, v < 0 ? ax.lo : ax.hi));
  }
  return h('span.minister__stance', { title: full.join('；') || '三条路线上都居中' }, chips.length ? chips : h('i', null, '立场居中'));
}

function actionRow(acts: CabinetAction[], phase: Phase): HTMLElement | null {
  if (!acts.length) return null;
  return h('div.minister__acts', null,
    acts.map((a) => {
      // 不可用时优先原样显示后端给的理由（含「现在不是时候」）；后端没给才按本地门槛猜。
      const local = a.cooldown_left > 0 ? `还要等 ${a.cooldown_left} 天` : (a.holder ? '政权资本不够' : '职位出缺');
      const why = a.available ? '' : (a.reason?.trim() || local);
      return h('span.cact', null,
        h('button.btn.btn--sm.btn--paper', {
          type: 'button',
          disabled: !a.available,
          title: a.available ? `${a.desc}（消耗 ${a.cost} 点政权资本，${a.cooldown} 天一次）` : why,
          onClick: () => void store.send({ cmd: 'cabinet_action', id: a.id }),
        }, a.cooldown_left > 0 ? `${a.name} · ${a.cooldown_left} 天` : `${a.name} · ${a.cost} 点`),
        windowChip(a.window, phase),
        why ? h('span.cact__why', null, why) : null);
    }));
}

function postRoster(s: State): HTMLElement {
  const posts = s.politics.posts ?? [];
  const axes = s.politics.axes ?? [];
  const actions = s.politics.cabinet_actions ?? [];
  if (!posts.length) return roster(s);
  const byId = new Map(s.people.map((p) => [p.id, p]));
  return sec('内阁职位', 'report', `${posts.filter((p) => p.holder).length} / ${posts.length} 席`, 'cpanel--roster',
    h('div.ministers', null,
      posts.map((post) => {
        const person = byId.get(post.holder);
        const mine = actions.filter((a) => a.post === post.id);
        if (!person) {
          return h('div.minister.is-vacant', null,
            h('div.minister__main', null,
              h('div.minister__head', null, h('span.minister__name', null, '出缺'), h('span.minister__stage', null, post.title)),
              h('div.minister__role.t-kai', null, post.military ? '军人入阁' : '空缺'),
              actionRow(mine, s.time.phase)));
        }
        const el = postCard(person, s, post, axes, actionRow(mine, s.time.phase));
        el.querySelector('.minister__role')?.replaceChildren(post.title, post.military ? ' · 军人入阁' : '');
        return el;
      })));
}

/** 旧版派系卡（后端没给记录时的回退）。 */
function factionCards(s: State): HTMLElement {
  return sec('派系', 'press', `${s.politics.factions.length} 派`, 'cpanel--factions',
    h('div.factions', null,
      s.politics.factions.map((f) => {
        const level = f.hostile ? 'bad' : f.strength >= 45 ? 'warn' : 'ok';
        return h('article.faction', { dataset: { hostile: String(f.hostile) } },
          h('div.faction__top', null,
            h('span.faction__name', null, f.name),
            f.hostile ? h('span.stamp', null, '敌对') : h('span.chip.faction__chip', null, '温和')),
          h('div.faction__bar', null,
            h('span.t-label', null, '实力'),
            meter(f.strength, level),
            h('b.t-num', null, f.strength.toFixed(0))));
      })));
}

// ---- 私下政治交易（契约 1.4）：14 天期承诺换当场倒戈支持，违约翻脸 ----

let dealPerson = '';
let dealPromise = '';
let dealSeq = 0;

/** 可以做交易的实权阁员：优先按职位表，没有职位表就退回名录。丘吉尔本人永远不在名单里（契约 24 §3.4）。 */
function dealTargets(s: State): Person[] {
  const byId = new Map(s.people.map((p) => [p.id, p]));
  const holders = (s.politics.posts ?? []).map((p) => p.holder).filter((x): x is string => !!x);
  const list = holders.map((id) => byId.get(id)).filter((p): p is Person => !!p && p.alive && p.id !== 'churchill');
  if (list.length) return list;
  return s.people.filter((p) => p.alive && p.id !== 'churchill' && CABINET_ROLE.test(p.role) && !NOT_CABINET.has(p.id));
}

function dealsBlock(s: State): HTMLElement {
  const cab = cabinetOf(s);
  const open = cab.deals_active.filter((d) => !d.fulfilled);
  const people = dealTargets(s);
  // 上一次选中的若是丘吉尔本人（名单已把他剔除），直接退回第一位
  const person = people.find((p) => p.id === dealPerson && p.id !== 'churchill') ?? people[0] ?? null;
  const opt = cab.deal_options.find((o) => o.id === dealPromise) ?? cab.deal_options[0] ?? null;
  const hoursLeft = s.hours_left ?? 0;
  const feel = person ? feelOf(person, s) : null;
  const who = person ? (person.short || person.name) : '';
  const why = !person || !opt
    ? '眼下没有可以交易的阁员'
    : open.length >= DEAL_MAX_ACTIVE
      ? `最多同时背 ${DEAL_MAX_ACTIVE} 个没兑现的承诺`
      : open.some((d) => d.person === person!.id)
        ? `和${who}已经有一笔没兑现的承诺了`
        : hoursLeft < 1
          ? '这一段没有时间了'
          : '';
  const pick = (on: boolean): string | undefined => (on ? 'is-on' : undefined);
  return sec('私下政治交易', 'cabinet', `${open.length} / ${DEAL_MAX_ACTIVE} 笔在身`, 'cpanel--deals',
    h('p.cpanel__hint.t-kai', null,
      `${DEAL_DAYS} 天期承诺换当场倒戈支持：未来 10 天内阁提案阻力 −12。到期没兑现，这位阁员当场翻脸（信任 −15、怨气 +18、内阁团结 −5）。`),
    open.length
      ? h('div.deals', null, open.map((d) => {
        const how = cab.deal_options.find((o) => o.id === d.promise)?.target_hint ?? '';
        return h('article.deal', { dataset: { urgent: String(d.days_left <= 3) } },
          h('div.deal__top', null,
            h('b.deal__who', null, d.person_name),
            h('span.deal__what', null, d.promise_zh),
            h('span.deal__days.t-num', { class: d.days_left <= 3 ? 'is-bad' : '' }, d.days_left <= 0 ? '今天到期' : `还剩 ${d.days_left} 天`)),
          how ? h('p.deal__how.t-kai', null, `怎么兑现：${how}`) : null,
          h('p.deal__reward.t-kai', null, `兑现：${d.reward_zh}`),
          h('p.deal__penalty.t-kai', null, `违约：${d.penalty_zh}`));
      }))
      : h('p.cpanel__empty.t-kai', null, '眼下没有背着的承诺。'),
    h('div.dealform', null,
      h('div.dealform__row', null,
        h('span.t-label', null, '找谁'),
        h('div.dealform__opts', null, people.map((p) =>
          h('button.btn.btn--sm.btn--paper', {
            type: 'button', class: pick(p.id === person?.id),
            title: feelOf(p, s).zh,
            onClick: () => { dealPerson = p.id; dealSeq++; store.emit(); },
          }, p.short || p.name)))),
      h('div.dealform__row', null,
        h('span.t-label', null, '承诺'),
        h('div.dealform__opts', null, cab.deal_options.map((o) =>
          h('button.btn.btn--sm.btn--paper', {
            type: 'button', class: pick(o.id === opt?.id), title: o.desc,
            onClick: () => { dealPromise = o.id; dealSeq++; store.emit(); },
          }, o.label)))),
      opt
        ? h('div.dealform__desc', null,
          h('p.t-kai', null, opt.desc),
          h('p.t-kai', null, `兑现方式：${opt.target_hint}`),
          h('p.t-kai', null, opt.cost_note))
        : null,
      person && feel && feel.feel !== 'self'
        ? h('p.dealform__feel.t-kai', { dataset: { feel: feel.feel } },
          feel.feel === 'favored'
            ? `和${who}合得来：谈完舒坦，压力 −3、精力回升。`
            : feel.feel === 'disliked'
              ? `和${who}不对付：陪笑脸会憋火，压力上涨（轻躁狂 / 躁狂期加倍）。`
              : `${who}：公事公办，谈不上好恶。`)
        : null,
      h('button.btn.btn--sm.btn--red.dealform__go', {
        type: 'button',
        disabled: !!why,
        title: why || '握手成交',
        onClick: () => {
          if (!person || !opt) return;
          void store.send({ cmd: 'cabinet_deal', person: person.id, promise: opt.id });
        },
      }, person && opt ? `与${who}握手成交 · 1 小时` : '握手成交 · 1 小时'),
      why ? h('p.dealform__why.t-kai', null, why) : null),
  );
}

function ministerInner(p: Person, s?: State): Child[] {
  const self = p.id === 'churchill';
  return [
    portrait(p, 'mportrait'),
    h('div.minister__main', null,
      h('div.minister__head', null,
        h('span.minister__name', null, p.short || p.name),
        h('span.minister__stage', null, stageZh(p.stage)),
        self ? h('span.minister__self', { title: '这是你自己：没有好恶，也不做自我交易' }, '首相 · 本人') : feelBadge(p, s)),
      h('div.minister__role.t-kai', null, p.role),
      h('div.rel', null,
        h('span.rel__k', null, '信任'),
        h('span.meter', { class: `meter--${p.trust >= 60 ? 'ok' : p.trust >= 40 ? 'warn' : 'bad'}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, p.trust))}%` })),
        h('span.rel__v.t-num', null, String(Math.round(p.trust))))),
  ];
}

/** 名录里的阁员卡：整张就是一个按钮。 */
function ministerCard(p: Person, s?: State): HTMLElement {
  const el = h('button.minister', { type: 'button', dataset: { self: String(p.id === 'churchill') }, title: '点开看详情' }, ...ministerInner(p, s));
  el.addEventListener('click', () => openPersonSheet(p));
  return el;
}

/**
 * 职位卡：卡上还要摆行动按钮，所以不能整张做成一个按钮（按钮里套按钮：键盘 Tab 进不到里面的按钮，
 * 点行动按钮还会冒泡去开人物卡）。改成"卡片 + 里面一个可点的头部按钮 + 卡片底下一排行动按钮"。
 */
function postCard(p: Person, s: State, post: CabinetPost, axes: { id: string; name: string; lo: string; hi: string }[], row: HTMLElement | null): HTMLElement {
  // 丘吉尔本人的职位卡不挂任何行动按钮：不给自我互动留入口（契约 24 §3.4）
  const self = p.id === 'churchill';
  const el = h('div.minister', { dataset: { self: String(self) } },
    h('button.minister__open', { type: 'button', title: '点开看详情', onClick: () => openPersonSheet(p) }, ...ministerInner(p, s)),
    self ? null : row);
  el.querySelector('.minister__main')?.append(stanceTag(post, axes));
  return el;
}

function moodLevelOf(p: Person): string {
  const m = p.mood;
  if (['bright', 'warm', 'confident', 'calm', 'steady'].includes(m)) return 'ok';
  if (['restless', 'sharp', 'ambitious', 'defiant', 'watchful', 'proud'].includes(m)) return 'warn';
  if (['low', 'bitter', 'somber', 'tired', 'austere'].includes(m)) return 'bad';
  return 'mute';
}

function roster(s: State): HTMLElement {
  const list = s.people.filter((p) => p.alive && CABINET_ROLE.test(p.role) && !NOT_CABINET.has(p.id));
  return sec('内阁成员名录', 'report', `${list.length} 人`, 'cpanel--roster',
    list.length
      ? h('div.ministers', null, list.map((p) => ministerCard(p, s)))
      : h('p.cpanel__empty.t-kai', null, '内阁尚未组建。'));
}

const EMPTY_MARK = `<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64" fill="none" stroke="currentColor" stroke-width="1.6" stroke-linecap="round" stroke-linejoin="round"><path d="M14 12h30l8 8v32H14z"/><path d="M44 12v8h8"/><path d="M21 28h22M21 36h22M21 44h13"/></svg>`;

function vision(s: State): HTMLElement {
  const dip = s.war.diplomacy as unknown as Record<string, number>;
  const pick = (k: string): number => Number(s.stat?.[k] ?? dip[k] ?? 0);
  const row = (k: string, zh: string, hint: string): HTMLElement => {
    const v = pick(k);
    const level = levelOf(v, 35, 60);
    return h('div.vision', { title: hint },
      h('div.vision__top', null, h('span.vision__k', null, zh), h('b.t-num', null, String(Math.round(v)))),
      meter(v, level));
  };
  return sec('战后与帝国', 'quill', null, 'cpanel--vision',
    row('postwar_vision', '战后愿景', '你对战后世界的构想。它决定选民在大选时是否认你。'),
    row('imperial_integrity', '帝国完整度', '自治领与殖民地是否还认伦敦。战争拖得越久，裂痕越深。'));
}

export function CabinetRoom(): Component {
  const el = h('div.cab');

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      memo(el, `${s.rev}|${s.time.date}|${dealSeq}|${modSig(s.modifiers ?? [])}`, () => [
        h('div.cab__top', null, pillarRow(s)),
        h('div.cab__cols', null,
          h('div.cab__col', null, legitimacyBlock(s), modifiersBlock(s), capitalBlock(s), ledgerCards(s), vision(s)),
          h('div.cab__col.cab__col--wide', null, dealsBlock(s), postRoster(s))),
      ]);
    },
  };
}
