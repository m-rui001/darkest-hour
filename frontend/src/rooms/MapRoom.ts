// 地图室：左侧 Canvas 地图，右侧操作区（战区方针 / 生产 / 科研 / 海空 / 外交）。
import type { ActiveBattle, ProposalPreview, RedeployAsset, SlipTargetKind, State, Theater } from '../types';
import * as api from '../api';
import type { Component } from '../store';
import { normalizeMapTab, store, memo } from '../store';
import { h, type Child } from '../dom';
import { icon } from '../ui/icons';
import { levelOf } from '../util/format';
import {
  ASSETS, ASSET_ZH, BAND_LEVEL, BAND_ZH, LEAK_BAND_ZH, LEAK_LEVEL, REDEPLOY_MAX, SLIP_COST_CAPITAL, STEP_ZH,
  actionSlipsOf, allowedPosturesOf, assessmentBand, bandChip, bandMeter, battleIdOf, battleInterventionsOf, battleOf,
  battleProgressOf, campaignGateOf, countOf, deploymentOf, deskOf, diploGateOf, gaffeBandOf, intelGateOf, intelMarksOf,
  intelOpsOf, isTheaterOccupied, isTheaterVacant, leakBandOf, modifierDir, normalizePostureId, redeployRisk,
  researchBandOf, researchBandTone, researchFailedOf, researchNoteOf, retryInOf, soeStepsOf, sourceFundingSteps,
  sourceReliabilityBand, sourceTrustBand, stepMeter, theaterRegionsOf, theaterStrengthOf, threatOf, unitLabelOf,
  windowChip, type Gate,
} from '../util/v2';
import { MapCanvas, type MapMode } from './MapCanvas';
import { colorOf, COUNTRY_ZH } from './mapData';
import { CrisisStrip } from './CrisisStrip';
import { primeDeskPanel, primeDeskSeq, spyOpsPanel } from './PrimeDesk';
import { isModalOpen } from '../scene/SceneModals';

/** 卡片上「已配属战略力量」胶囊的短名。 */
const ASSET_SHORT: Record<RedeployAsset, string> = { air: '空军', escorts: '护航', divisions: '预备师' };

const COMMANDER_ZH: Record<string, string> = {
  alan_brooke: '艾伦·布鲁克', gort: '戈特勋爵', pound: '庞德海军上将',
  cunningham: '坎宁安', wavell: '韦维尔', dowding: '道丁', montgomery: '蒙哥马利',
  stalin: '斯大林', auchinleck: '奥金莱克',
};

const DIPLO_ZH: Record<string, string> = {
  usa: '美国', ussr: '苏联', dominions: '自治领', free_france: '自由法国', india: '印度',
  eire: '爱尔兰', spain: '西班牙', turkey: '土耳其', ultra: '密码情报', intelligence: '情报网',
  radar: '雷达网', air_defense: '防空体系', imperial_integrity: '帝国完整', postwar_vision: '战后构想',
};

function sec(title: string, ico: string, note: string | null, ...body: Child[]): HTMLElement {
  return h(
    'section.mpanel',
    null,
    h('header.mpanel__head', null,
      h('span.mpanel__icon', null, icon(ico)),
      h('h3.mpanel__title', null, title),
      note ? h('span.mpanel__note', null, note) : null),
    h('div.mpanel__body', null, body),
  );
}

function meter(v: number, level: string): HTMLElement {
  return h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, v))}%` }));
}

/** 迷你趋势（示意）：由当前值与确定性噪声生成的 12 周折线。 */
function spark(value: number, seed: number, tone: 'brass' | 'red' | 'green'): SVGSVGElement {
  const W = 96, H = 26;
  const pts: string[] = [];
  for (let i = 0; i < 12; i++) {
    const n = Math.sin(seed * 3.1 + i * 1.7) * 0.5 + Math.sin(seed + i * 0.6) * 0.35;
    const y = H / 2 - n * (H * 0.36) - (i / 11 - 0.5) * 4;
    pts.push(`${((i / 11) * W).toFixed(1)},${Math.max(2, Math.min(H - 2, y)).toFixed(1)}`);
  }
  const stroke = tone === 'red' ? '#a3221a' : tone === 'green' ? '#2c4a3b' : '#b08d3e';
  const el = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
  el.setAttribute('viewBox', `0 0 ${W} ${H}`);
  el.setAttribute('class', 'spark');
  el.setAttribute('aria-hidden', 'true');
  el.innerHTML =
    `<polyline points="${pts.join(' ')}" fill="none" stroke="${stroke}" stroke-width="1.6" stroke-linejoin="round" stroke-linecap="round"/>` +
    `<circle cx="${W}" cy="${pts[11].split(',')[1]}" r="2.2" fill="${stroke}"/>` +
    `<title>${value}</title>`;
  return el;
}

function statRow(k: string, v: string, m?: number, level = 'warn', extra?: Node | null): HTMLElement {
  return h('div.mrow', null,
    h('span.mrow__k', null, k),
    h('span.mrow__v.t-num', null, v),
    m === undefined ? null : meter(m, level),
    extra ?? null);
}

// ---- 「本日办结」红签：产线 / 科研 / 提案 / 情报一键强推 ----

/** 贴一张红签的小按钮：红签用完或资本不足时禁用，理由写进 title。 */
function slipButton(kind: SlipTargetKind, id: string, label = '贴红签'): HTMLElement {
  const s = store.state;
  const { left } = actionSlipsOf(s);
  const cap = s?.headline.political_capital ?? 0;
  const why = left < 1
    ? '今天的 2 张红签已经用完'
    : cap < SLIP_COST_CAPITAL
      ? `贴红签要 ${SLIP_COST_CAPITAL} 点政权资本，现在不够`
      : '';
  return h(
    'button.btn.btn--sm.btn--slip',
    {
      type: 'button',
      disabled: !!why,
      title: why || `贴一张「本日办结」红签：−1 红签 · −${SLIP_COST_CAPITAL} 资本，强推加速`,
      onClick: (ev: Event) => {
        ev.stopPropagation();
        void store.send({ cmd: 'use_action_slip', target_kind: kind, target_id: id });
      },
    },
    icon('pin'),
    label,
  );
}

/** 面板顶上的红签余量条：告诉玩家今天还剩几张、贴上去会怎样。 */
function slipHead(text: string): HTMLElement {
  const { left, max } = actionSlipsOf(store.state);
  return h(
    'div.sliphead',
    { class: left > 0 ? '' : 'is-out' },
    h('span.sliphead__tag', null, '本日办结'),
    h('b.t-num', null, `${left}/${max}`),
    h('span.sliphead__text.t-kai', null, text),
  );
}

// ---- 调防：战略预备队跨战区调拨（拆东墙补西墙）----

let depAsset: RedeployAsset = 'air';
let depFrom = '';
let depAmount = 1;
let depSeq = 0;
/** 哪张战区卡片展开了「调兵增援」。 */
let reinforceOpen = '';

/** 在途转场队列：调走的部队 3–4 天后才到。 */
function transitQueue(s: State): HTMLElement {
  const dep = deploymentOf(s);
  const nameOf = (id: string): string => dep.theaters.find((t) => t.id === id)?.name ?? id;
  return h(
    'div.deptransit',
    null,
    h('div.tech__queue-head.t-type', null, '在途转场队列'),
    dep.in_transit.length
      ? dep.in_transit.map((x) =>
        h('div.deptransit__row', null,
          h('b', null, `${x.amount} 支${x.asset_zh}`),
          h('span.t-kai', null, `${nameOf(x.from)} → ${nameOf(x.to)}`),
          h('span.t-num', { class: x.days_left <= 1 ? 'is-bad' : '' }, x.days_left <= 0 ? '今天到位' : `还剩 ${x.days_left} 天`)))
      : h('p.mpanel__empty.t-kai', null, '眼下没有部队在路上。'),
  );
}

/** 卡片内一键调兵：从其他战区抽调空军 / 护航 / 预备师过来，明牌提示原战区缺口风险。 */
function reinforceBlock(s: State, target: Theater): HTMLElement {
  const dep = deploymentOf(s);
  const others = dep.theaters.filter((t) => t.id !== target.id);
  const from = others.find((t) => t.id === depFrom && t[depAsset] >= 1) ?? others.find((t) => t[depAsset] >= 1) ?? null;
  const have = from ? from[depAsset] : 0;
  const max = Math.max(0, Math.min(REDEPLOY_MAX, have));
  const amount = Math.max(1, Math.min(depAmount, Math.max(1, max)));
  const hoursLeft = s.hours_left ?? 0;
  const canSend = !!from && max >= 1 && hoursLeft >= 1;
  const pick = (on: boolean): string | undefined => (on ? 'is-on' : undefined);
  const stop = (ev: Event): void => ev.stopPropagation();
  return h(
    'div.treinforce',
    { dataset: { theater: target.id } },
    h('div.treinforce__row', null,
      h('span.t-label', null, '调什么'),
      h('div.treinforce__opts', null, ASSETS.map((a) =>
        h('button.btn.btn--sm.btn--paper', {
          type: 'button', class: pick(a === depAsset), title: ASSET_ZH[a],
          onClick: (ev: Event) => { stop(ev); depAsset = a; depSeq++; store.emit(); },
        }, ASSET_SHORT[a])))),
    h('div.treinforce__row', null,
      h('span.t-label', null, '从哪里抽'),
      h('div.treinforce__opts', null, others.map((t) =>
        h('button.btn.btn--sm.btn--paper', {
          type: 'button', class: pick(t.id === from?.id), disabled: t[depAsset] < 1,
          title: t[depAsset] < 1 ? `${t.name}没有${ASSET_ZH[depAsset]}可调` : `从${t.name}抽调`,
          onClick: (ev: Event) => { stop(ev); depFrom = t.id; depSeq++; store.emit(); },
        }, `${t.name} ${t[depAsset]}`)))),
    h('div.treinforce__row', null,
      h('span.t-label', null, '抽多少'),
      h('div.treinforce__opts', null, [1, 2, 3, 4].map((n) =>
        h('button.btn.btn--sm.btn--paper', {
          type: 'button', class: pick(n === amount), disabled: n > max,
          title: n > max ? `${from?.name ?? ''}只剩 ${have} 支` : `抽 ${n} 支`,
          onClick: (ev: Event) => { stop(ev); depAmount = n; depSeq++; store.emit(); },
        }, `${n} 支`)))),
    h('p.treinforce__risk.t-kai', null, from ? `抽走后的缺口：${redeployRisk(from.id, depAsset)}` : '没有别的战区还有可调的部队。'),
    h('button.btn.btn--sm.btn--red.treinforce__go', {
      type: 'button',
      disabled: !canSend,
      title: !from ? '先选一个能抽调的战区'
        : max < 1 ? `${from.name}没有${ASSET_ZH[depAsset]}可调`
          : hoursLeft < 1 ? '这一段没有时间了' : '调防要 1 小时',
      onClick: (ev: Event) => {
        stop(ev);
        if (!from) return;
        void store.send({ cmd: 'redeploy', asset: depAsset, from_theater: from.id, to_theater: target.id, amount });
      },
    }, from ? `从${from.name}抽 ${amount} 支${ASSET_ZH[depAsset]}来${target.name} · 1 小时` : '没有可调的部队'),
  );
}

/**
 * 无驻军战区的简化卡（陷落 / 脱离接触）。
 * 没有我方部队就没有可下的训令：士气 / 控制 / 准备三条进度条、四个姿态标签、
 * 「当前训令」与逐条禁用原因全部不画——不让玩家对着空气做决定。
 * 顶部「暂无驻军」徽章保留；敌军占领时给出真实的重新进入途径（调兵增援 / 战役事件）。
 */
function vacantTheaterCard(s: State, t: Theater, focus: (t: Theater) => void, focused: boolean): HTMLElement {
  const strength = theaterStrengthOf(t);
  const threat = threatOf(t);
  const regions = theaterRegionsOf(t, s);
  const occupied = isTheaterOccupied(t);
  const open = reinforceOpen === t.id;
  const stop = (ev: Event): void => ev.stopPropagation();
  return h('div.theater.theater--vacant', {
    class: focused ? 'is-focused' : undefined,
    dataset: { theater: t.id, threat: threat.level },
    tabindex: '0',
    role: 'group',
    'aria-label': `${t.name}：暂无驻军。点击在地图上定位并高亮管辖地区`,
    onClick: () => focus(t),
    onKeydown: (ev: KeyboardEvent) => {
      if (ev.target !== ev.currentTarget) return;
      if (ev.key !== 'Enter' && ev.key !== ' ') return;
      ev.preventDefault();
      focus(t);
    },
  },
    h('div.theater__top', null,
      h('span.theater__name', null, t.name),
      h('span.theater__cmd.t-kai', null, COMMANDER_ZH[t.commander] ?? t.commander),
      h('span.theater__threat', { dataset: { level: threat.level }, title: threat.zh }, threat.zh)),
    h('div.theater__forces', null,
      h('span.theater__unit.t-num', { title: '我方兵力（海战区按护航舰队编队数算）' }, unitLabelOf(t)),
      h('span.theater__foe.t-num', {
        class: strength.enemy > strength.allied ? 'is-bad' : '',
        title: '敌军兵力：敌我对比',
      }, `敌 ${strength.enemy.toFixed(1)}`)),
    regions.zh
      ? h('div.theater__regions.t-kai', { title: '点击整张卡片：地图定位并高亮这一片地区' }, icon('pin'), h('span', null, regions.zh))
      : null,
    h('div.theater__void', { dataset: { state: occupied ? 'fallen' : 'quiet' } },
      h('div.theater__void-title', null, occupied ? '已陷落 / 无我方部队' : '已脱离接触'),
      h('p.theater__void-text.t-kai', null, occupied ? '敌军占领中，等待反攻窗口。这里没有我方部队，没有可下的训令。' : '该地区已无交战。')),
    occupied
      ? h('div.theater__reenter', null,
        h('span.t-label', null, '如何重新进入'),
        h('p.theater__reenter-text.t-kai', null,
          '用「调兵增援」从其他战区抽调预备师进驻（每次 1 小时，3–4 天抵达）；'
          + '部分战区要等战役事件（如 1944 年「霸王」行动在诺曼底登陆）才会有部队重新上岸。'),
        h('button.btn.btn--sm.btn--paper.theater__reinforce', {
          type: 'button',
          class: open ? 'is-on' : undefined,
          'aria-expanded': String(open),
          title: open ? '收起调拨条' : '该战区没有我方部队：从其他战区抽调预备师进驻后，才谈得上训令',
          onClick: (ev: Event) => { stop(ev); reinforceOpen = open ? '' : t.id; depSeq++; store.emit(); },
        }, icon('advance'), open ? '收起调拨' : '调兵增援 · 重新进驻'))
      : null,
    open && occupied ? reinforceBlock(s, t) : null,
  );
}

/**
 * 战局与调防（契约 24 §2.1）：合并原「战区」+「调防」。
 * 上层精简努力度条；下层每张战区卡片自带管辖地区、敌我对比、已配属力量、
 * 4 档动态姿态与卡片内一键调兵；底部附在途转场队列。
 */
function warPanel(s: State, focus: (t: Theater) => void, focusedTheater: string | null): HTMLElement {
  const GATE = 0.45;
  const effort = s.effort ?? 1;
  const stall = s.stall_days ?? 0;
  const unready = s.unready_days ?? 0;
  const dep = deploymentOf(s);
  const stop = (ev: Event): void => ev.stopPropagation();
  return sec('战局与调防', 'map', `${s.war.theaters.length} 个战区`,
    // 战局努力度：吨位 / 制空 / 准备度 / 装备库存的综合。长期低于三成，前线会被推回来。
    h('div.effort', { class: effort < 0.32 ? 'is-bad' : effort < 0.5 ? 'is-warn' : '' },
      h('span.t-type', null, '战局努力度'),
      meter(effort * 100, effort < 0.32 ? 'bad' : effort < 0.5 ? 'warn' : 'ok'),
      h('span.t-num', null, `${Math.round(effort * 100)}%`),
      stall > 0 ? h('span.effort__stall', null, `停摆 ${stall} 天`) : null,
      unready > 0 ? h('span.effort__stall', null, `准备不足 ${unready}/120 天`) : null,
      (s.idle_days ?? 0) > 0 ? h('span.effort__stall', null, `怠政 ${s.idle_days} 天：红盒子里有呈文没批，资本每天 −${(s.idle_drain ?? 0).toFixed(1)}`) : null,
      h('p.mpanel__hint.t-kai', null,
        `进攻节奏 ×${(s.tempo ?? 1).toFixed(2)}（补给、制空、准备度、装备库存的综合；1.00 是史实速度）。`
        + (effort < 0.32 ? '现在低于三成：每 30 天前线会被推回一截，连续 120 天战争会输在补给上。' : '')
        + (unready > 0 ? `有战区训令过期、部队没准备好：连续 120 天会自己垮掉（已 ${unready} 天）。给它们下一道训令。` : ''))),
    s.war.theaters.map((t) => {
      const focused = focusedTheater === t.id;
      // 无驻军的战区：不画进度条、不画姿态标签、不列禁用原因——换成「陷落 / 脱离接触」简化卡。
      if (isTheaterVacant(t)) return vacantTheaterCard(s, t, focus, focused);
      const readiness = t.readiness ?? 0.5;
      const strength = theaterStrengthOf(t);
      const threat = threatOf(t);
      const regions = theaterRegionsOf(t, s);
      const mine = dep.theaters.find((x) => x.id === t.id);
      const postures = allowedPosturesOf(t, s);
      const current = normalizePostureId(t.posture);
      const open = reinforceOpen === t.id;
      const blocked = postures.filter((p) => !p.enabled && p.reason);
      const active = postures.find((p) => p.id === current);
      // 情报的余波落在这个战区上：采信对了在帮忙，采信错了或错过了在还账
      const marks = (intelMarksOf(s.intel) ?? []).filter((m) => m.theater_id === t.id);
      return h('div.theater', {
        class: focused ? 'is-focused' : undefined,
        dataset: { theater: t.id, threat: threat.level },
        tabindex: '0',
        role: 'group',
        'aria-label': `${t.name}：点击在地图上定位并高亮管辖地区`,
        onClick: () => focus(t),
        onKeydown: (ev: KeyboardEvent) => {
          if (ev.target !== ev.currentTarget) return;
          if (ev.key !== 'Enter' && ev.key !== ' ') return;
          ev.preventDefault();
          focus(t);
        },
      },
        h('div.theater__top', null,
          h('span.theater__name', null, t.name),
          h('span.theater__cmd.t-kai', null, COMMANDER_ZH[t.commander] ?? t.commander),
          h('span.theater__threat', { dataset: { level: threat.level }, title: threat.zh }, threat.zh)),
        h('div.theater__forces', null,
          h('span.theater__unit.t-num', { title: '我方兵力（海战区按护航舰队编队数算）' }, unitLabelOf(t)),
          h('span.theater__foe.t-num', {
            class: strength.enemy > strength.allied ? 'is-bad' : '',
            title: '敌军兵力：敌我对比',
          }, `敌 ${strength.enemy.toFixed(1)}`),
          t.foreign ? h('span.chip.theater__foreign', null, '外国战区') : null),
        regions.zh
          ? h('div.theater__regions.t-kai', { title: '点击整张卡片：地图定位并高亮这一片地区' }, icon('pin'), h('span', null, regions.zh))
          : null,
        marks.map((m) => h('div.theater__intel.t-kai', {
          class: m.good === false ? 'is-bad' : '',
          title: m.good === false ? '情报亏空：这段时间准备度与士气每天继续往下掉' : '情报余利：这段时间准备度与士气每天继续往上涨',
        }, icon('spy'), h('span', null, `${m.good === false ? '情报亏空' : '情报余利'}：${m.note}`),
        h('span.theater__intel-days.t-num', null, m.days_left > 0 ? `还剩 ${m.days_left} 天` : '今天收效'))),
        h('div.theater__bars', null,
          h('span.theater__bar', null, h('span.t-label', null, '士气'), meter(t.morale * 100, levelOf(t.morale * 100))),
          h('span.theater__bar', null, h('span.t-label', null, '控制'), meter(t.control * 100, levelOf(t.control * 100))),
          h('span.theater__bar.theater__bar--gate', {
            title: '准备度：稳守整备时积累，进攻时消耗；主动攻势需要 45% 以上。',
          }, h('span.t-label', null, '准备'), meter(readiness * 100, levelOf(readiness * 100, GATE * 100, 70)))),
        h('div.theater__deploy', null,
          h('span.t-label', null, '已配属'),
          mine
            ? ASSETS.map((a) => h('span.theater__asset', { class: mine[a] > 0 ? undefined : 'is-none', title: ASSET_ZH[a] }, `${ASSET_SHORT[a]} ${mine[a]}`))
            : h('span.theater__asset.is-none', null, '暂无配属'),
          t.foreign ? null : h('button.btn.btn--sm.btn--paper.theater__reinforce', {
            type: 'button',
            class: open ? 'is-on' : undefined,
            'aria-expanded': String(open),
            title: open ? '收起调拨条' : '从其他战区抽调力量来这个战区',
            onClick: (ev: Event) => { stop(ev); reinforceOpen = open ? '' : t.id; depSeq++; store.emit(); },
          }, icon('advance'), open ? '收起调拨' : '调兵增援')),
        open && !t.foreign ? reinforceBlock(s, t) : null,
        t.foreign ? null : h('div.theater__postures', { role: 'group', 'aria-label': `${t.name} 姿态` },
          postures.map((p) => h('button.pbtn', {
            type: 'button',
            class: [p.id === current ? 'is-on' : '', p.enabled ? '' : 'is-blocked'].filter(Boolean).join(' ') || undefined,
            'aria-disabled': p.enabled ? undefined : 'true',
            title: p.enabled ? `${p.label}：${p.effect_short || ''}` : `${p.label}不可用：${p.reason}`,
            onClick: (ev: Event) => {
              stop(ev);
              if (!p.enabled) {
                store.pushToast(`${t.name}：${p.reason}`, 'error');
                return;
              }
              void store.send({ cmd: 'set_posture', theater: t.id, posture: p.id });
            },
          }, p.label))),
        active?.effect_short ? h('p.theater__effect.t-kai', null, `当前「${active.label}」：${active.effect_short}`) : null,
        blocked.length ? h('p.theater__why.t-kai', null, blocked.map((p) => `${p.label}：${p.reason}`).join('；')) : null,
        t.recommended_hint ? h('p.theater__hint.t-kai', null, icon('quill'), h('span', null, t.recommended_hint)) : null,
        (t.reaffirm_cooldown ?? 0) > 0
          ? h('p.theater__cool.t-kai', null, `还要 ${t.reaffirm_cooldown} 天才能再次免费重申训令：前线需要新指令或增援。`)
          : null,
      );
    }),
    transitQueue(s));
}

// 转产草稿（本地状态）：每条线打算调到几座工厂。提交前要过提案预览。
// draftSeq 是本地草稿 / 预览的版本号：抽屉的 memo 键必须带上它，否则 +/- 与「评估这个方案」
// 的变化会被 memo 吞掉，界面上数字不跳、预览卡不出现。
const prodDraft = new Map<string, number>();
let prodPreview: { line: string; payload: string; pv: ProposalPreview } | null = null;
let draftSeq = 0;
let previewBusy: string | null = null;

/** 改草稿：清掉旧预览，版本号 +1，让抽屉重画。 */
function setDraft(line: string, value: number): void {
  prodDraft.set(line, value);
  prodPreview = null;
  draftSeq++;
  store.emit();
}

/** 清掉某条线的草稿。 */
function clearDraft(line: string): void {
  prodDraft.delete(line);
  prodPreview = null;
  draftSeq++;
  store.emit();
}

/** 评估这个方案：带加载态，失败弹 toast（契约 2.2）。 */
async function previewProposal(kind: string, payload: string, lineId: string): Promise<void> {
  previewBusy = lineId;
  draftSeq++;
  store.emit();
  const r = await api.proposalPreview(kind, payload);
  previewBusy = null;
  if (r.ok && r.preview) {
    prodPreview = { line: lineId, payload, pv: r.preview };
  } else {
    prodPreview = null;
    store.pushToast(r.error ?? '这个方案现在评估不了', 'error');
  }
  draftSeq++;
  store.emit();
}

function proposalsBlock(s: State): HTMLElement | null {
  const ps = (s.proposals ?? []).filter((p) => p.open);
  if (!ps.length) return null;
  return h('div.proplist', null,
    h('div.proplist__head', null, `在办提案 ${ps.length} / ${s.proposal_slots ?? 3}`),
    slipHead('贴在提案上：提前 5 天落地'),
    ps.map((p) =>
      h('div.prop', null,
        h('div.prop__top', null, h('span.prop__title', null, p.title), h('span.prop__days.t-num', null, `${p.days_left} 天`)),
        h('div.prop__meta.t-kai', null, `主管：${p.sponsor_name} · 推动力 ${p.push.toFixed(0)} / 阻力 ${p.resist.toFixed(0)}`),
        p.note ? h('div.prop__note.t-kai', null, p.note) : null,
        h('div.prop__acts', null,
          slipButton('proposal', p.id),
          h('button.btn.btn--sm.btn--paper', { onClick: () => void store.send({ cmd: 'cancel_proposal', id: p.id }) }, '撤回')))));
}

function productionPanel(s: State): HTMLElement {
  const war = s.war;
  const total = war.factories_total ?? war.production.reduce((n, p) => n + p.factories, 0);
  const assigned = war.production.reduce((n, p) => n + p.factories, 0);
  const idle = Math.max(0, total - assigned);
  const civ = war.civilian_share ?? 0;
  const raw = war.raw_eff ?? 1;
  const hoursLeft = s.hours_left ?? 0;
  return sec('生产线', 'report', `工厂 ${assigned} / ${total}`,
    slipHead('贴在产线上：效率 +0.08，立刻补一笔应急产出'),
    h('div.prodsum', null,
      h('div.prodsum__row', { title: idle > 0 ? '闲置的工厂在造民用品' : '全部开工' },
        h('span', null, '闲置工厂'),
        h('b.t-num', { class: idle > 0 ? 'is-warn' : '' }, `${idle} 座`),
        h('span.prodsum__hint.t-kai', null, idle > 0 ? '闲置的工厂在造民用品' : '全部开工')),
      h('div.prodsum__row', { title: civ < 0.16 ? '低于 16%：配给恶化、罢工会掉效率' : '民生还撑得住' },
        h('span', null, '民用品占比'),
        h('b.t-num', { class: civ < 0.16 ? 'is-bad' : '' }, `${Math.round(civ * 100)}%`),
        h('span.prodsum__hint.t-kai', null, civ < 0.16 ? '低于 16%：配给恶化、罢工会掉效率' : '民生还撑得住')),
      h('div.prodsum__row', { title: '随商船吨位波动' },
        h('span', null, '原料开工率'),
        h('b.t-num', { class: raw < 0.8 ? 'is-bad' : '' }, `${Math.round(raw * 100)}%`),
        h('span.prodsum__hint.t-kai', null, '随商船吨位波动')),
      h('div.prodsum__row', { title: '提案要花 1 小时' },
        h('span', null, '这一段还能办公'),
        h('b.t-num', { class: hoursLeft <= 0 ? 'is-bad' : '' }, `${hoursLeft} 小时`),
        h('span.prodsum__hint.t-kai', null, '提案要花 1 小时')),
    ),
    war.production.map((p) => {
      const draft = prodDraft.get(p.id) ?? p.factories;
      const short = p.stock < p.need * 0.8;
      const pv = prodPreview && prodPreview.line === p.id ? prodPreview.pv : null;
      return h('div.prod', null,
        h('div.prod__top', null,
          h('span.prod__name', null, p.name),
          h('span.prod__out.t-num', null, `${p.output.toFixed(1)} / 日`),
          h('span.prod__stock.t-num', { class: short ? 'is-bad' : '', title: '库存 / 需求' }, `${Math.round(p.stock)} / ${Math.round(p.need)}`)),
        h('div.prod__ctrl', null,
          h('button.stepbtn', { 'aria-label': `把${p.name}的目标减少一座`, onClick: () => setDraft(p.id, Math.max(0, draft - 1)) }, '−'),
          h('span.prod__fac.t-num', { title: `现在是 ${p.factories} 座` }, `${draft}`),
          h('button.stepbtn', { 'aria-label': `把${p.name}的目标增加一座`, onClick: () => setDraft(p.id, Math.min(total, draft + 1)) }, '+'),
          h('span.prod__eff', null, '效率'),
          meter(p.efficiency * 100, levelOf(p.efficiency * 100, 50, 75)),
          slipButton('production', p.id)),
        draft !== p.factories
          ? h('div.prod__draft', null,
            h('span.t-kai', null, `${p.factories} → ${draft} 座。转产要过会：效率会掉一截，主管阁员可能不答应。`),
            h('button.btn.btn--sm.btn--paper', {
              disabled: hoursLeft < 1 || previewBusy === p.id,
              'aria-busy': previewBusy === p.id ? 'true' : undefined,
              title: hoursLeft < 1 ? '这一段没有时间了' : '先看看推动力够不够',
              onClick: () => void previewProposal('production', `line=${p.id};factories=${draft}`, p.id),
            }, previewBusy === p.id ? '评估中……' : '评估这个方案'))
          : null,
        pv
          ? h('div.prodpv', null,
            h('div.prodpv__row', null, h('span', null, '推动力'), h('b.t-num', null, String(Math.round(pv.push))), h('span', null, '阻力'), h('b.t-num', null, String(Math.round(pv.resist)))),
            h('div.prodpv__row', null, h('span', null, '投入资本'), h('b.t-num', null, `${pv.cost} 点`), h('span', null, '落地'), h('b.t-num', null, `${pv.lead_days} 天`)),
            pv.sponsor_name ? h('div.prodpv__row', null, h('span', null, '主管阁员'), h('b', null, pv.sponsor_name)) : null,
            pv.accepted
              ? h('p.prodpv__ok.t-kai', null, '推动力够。可以压过主管阁员。')
              : h('p.prodpv__no.t-kai', null, `推动力不够：${pv.why || '主管阁员不答应'}。硬压会被驳回，资本只退一半。`),
            h('div.prodpv__acts', null,
              h('button.btn.btn--sm.btn--red', {
                disabled: hoursLeft < 1,
                onClick: () => { void store.send({ cmd: 'propose', kind: 'production', payload: prodPreview!.payload, extra: 0 }); clearDraft(p.id); },
              }, pv.accepted ? '提交提案' : '硬压过去'),
              h('button.btn.btn--sm.btn--paper', { onClick: () => clearDraft(p.id) }, '算了')))
          : null);
    }),
    proposalsBlock(s),
  );
}

// 科研：首相不选课题。等呈文递上来再批示。
function researchPanel(s: State): HTMLElement {
  const r = s.war.research;
  const failed = researchFailedOf(r);
  return sec('科研', 'study', `研究位 ${r.active.length} / ${r.slots}`,
    slipHead('贴在科研上：进度立推进 12 天——但催得越急，越容易做砸'),
    r.active.length
      ? r.active.map((a) => {
        const band = researchBandOf(a.band);
        const tone = researchBandTone(band);
        const attempts = countOf(a.attempts);
        const rushed = countOf(a.rushed);
        const note = researchNoteOf(a);
        return h('div.tech', null,
          h('div.tech__top', null,
            h('span.tech__name', null, a.name),
            h('span.bandchip', { dataset: { tone }, title: '成不成的大致把握' }, h('span.bandchip__k', null, '把握'), h('b.bandchip__v', null, band)),
            h('span.tech__days.t-num', null, `${a.days_left} 天`)),
          meter(a.progress * 100, 'ok'),
          note ? h('p.tech__note.t-kai', null, note) : null,
          h('div.tech__acts', null,
            attempts > 1 ? h('span.tech__tries', null, `第 ${attempts} 次尝试`) : null,
            rushed > 0 ? h('span.tech__tries.is-bad', null, `已被红签催办 ${rushed} 次`) : null,
            slipButton('research', a.id, '红签催办 · 把握会降')));
      })
      : h('p.mpanel__empty.t-kai', null, '没有进行中的研究。'),
    h('p.mpanel__hint.t-kai', null, '课题由主管阁员与科学顾问提出，首相不选课题——等他们把立项呈文递进红盒子，再决定批不批、拨多少款。课题可能失败：失败的会记下来，隔些日子才能再提。'),
    r.available.length
      ? h('div.tech__queue', null,
        h('div.tech__queue-head.t-type', null, '在排队的课题'),
        r.available.slice(0, 6).map((t) => {
          const band = researchBandOf(t.band);
          const tries = countOf(t.failed);
          const retry = retryInOf(t);
          return h('div.techavail', null,
            h('div.techavail__text', null,
              h('span.techavail__name', null, t.name,
                h('span.bandchip', { dataset: { tone: researchBandTone(band) }, title: '成不成的大致把握' }, h('span.bandchip__k', null, '把握'), h('b.bandchip__v', null, band))),
              h('span.techavail__meta.t-num', null, `${t.days} 天${tries > 0 ? ` · 失败过 ${tries} 次` : ''}${tries > 0 ? (retry > 0 ? ` · ${retry} 天后才能再提` : ' · 现在可以再提') : ''}`),
              t.failure_note ? h('span.techavail__fail.t-kai', null, t.failure_note) : null));
        }))
      : null,
    failed.length
      ? h('div.tech__queue', null,
        h('div.tech__queue-head.t-type', null, '失败过的课题'),
        failed.map((f) =>
          h('div.techavail.is-failed', null,
            h('div.techavail__text', null,
              h('span.techavail__name', null, f.name),
              h('span.techavail__meta.t-num', null, `失败 ${f.failed} 次`),
              f.note ? h('span.techavail__fail.t-kai', null, f.note) : null))))
      : null,
    proposalsBlock(s),
  );
}

/** 受时段限制的按钮：后端说不行就原样亮出后端的理由；否则只按本地门槛灰显。 */
function gatedAct(
  label: string,
  gate: Gate,
  local: string,
  tip: string,
  cls: string,
  onClick: () => void,
): HTMLElement {
  const blocked = !gate.available;
  const why = blocked ? (gate.reason || '现在做不了') : local;
  return h('span.gated', null,
    h('button.btn.btn--sm', {
      type: 'button',
      class: cls,
      disabled: !!why,
      title: why || tip,
      onClick,
    }, label),
    windowChip(gate.window, store.state?.time.phase),
    blocked && gate.reason ? h('span.gated__why', null, gate.reason) : null);
}

// 情报：首相不知道什么是真的。
function intelPanel(s: State): HTMLElement {
  const it = s.intel;
  if (!it) {
    return sec('情报与暗战', 'focus', '—',
      spyOpsPanel(s),
      h('p.mpanel__empty.t-kai', null, '情报机构还没有递上任何东西。'));
  }
  const hoursLeft = s.hours_left ?? 0;
  const cap = s.headline.political_capital;
  const phase = s.time.phase;
  const pending = it.assessments.filter((a) => a.state === 'pending' || a.state === 'verified');
  const done = it.assessments.filter((a) => a.state !== 'pending' && a.state !== 'verified').slice(-4).reverse();
  const leak = leakBandOf(it);
  const leakBad = leak >= 2;
  const ultraGate = intelGateOf(it, 'ultra');
  const actGate = intelGateOf(it, 'act');
  const verifyGate = intelGateOf(it, 'verify');
  const doubtGate = intelGateOf(it, 'doubt');
  const fundGate = intelGateOf(it, 'fund');
  const soe = soeStepsOf(it);
  const marks = intelMarksOf(it) ?? [];
  const ops = intelOpsOf(it) ?? [];
  const fundLocal = hoursLeft < 1 ? '没有时间了' : cap < 3 ? '要 3 点政权资本' : '';
  return sec('情报与暗战', 'focus', `${pending.length} 份`,
    slipHead('贴在情报上：立刻免费核实真伪'),
    // ---- Ultra ----
    h('div.intel__ultra', null,
      h('div.intel__ultra-top', null,
        h('span.intel__ultra-name', null, 'Ultra（密码破译）'),
        gatedAct(
          it.ultra_down_days > 0 ? `失效 ${it.ultra_down_days} 天` : it.ultra_enabled ? '启用中' : '已停用',
          ultraGate,
          it.ultra_down_days > 0 ? `布莱切利园还要瞎 ${it.ultra_down_days} 天` : hoursLeft < 1 ? '这一段没有时间了' : '',
          '开关 Ultra：开着情报更准，但泄露风险会涨',
          `btn--paper${it.ultra_enabled ? ' is-on' : ''}`,
          () => void store.send({ cmd: 'intel_ultra', on: !it.ultra_enabled }),
        )),
      h('div.intel__leak', null,
        h('span.t-type', null, '泄露风险'),
        bandMeter(leak, 3, LEAK_LEVEL[leak]),
        h('span.intel__leak-word', { dataset: { tone: LEAK_LEVEL[leak] } }, LEAK_BAND_ZH[leak])),
      h('p.mpanel__hint.t-kai', null, leakBad ? '德军快要察觉了：再这样用下去，恩尼格玛会换转子，布莱切利园要瞎三个月。' : '用得越多越准，也越容易被察觉。'),
      it.hubris_warn
        ? h('p.intel__hubris.t-kai', null, '你最近顺得有点多：下面这些"可信度"是你自己看高了的。核实一下再下训令，或者先睡一觉。')
        : null),
    spyOpsPanel(s),
    // ---- 情报正在影响 ----
    marks.length
      ? h('div.intel__list', null,
        h('div.tech__queue-head.t-type', null, '情报正在影响'),
        marks.map((m) =>
          h('div.intel__mark', null,
            h('b.intel__mark-where', null, m.theater_name || '前线'),
            h('span.intel__mark-note.t-kai', null, m.note),
            h('span.intel__mark-days.t-num', { class: m.days_left <= 1 ? 'is-bad' : '' }, m.days_left <= 0 ? '今天收效' : `还剩 ${m.days_left} 天`))))
      : null,
    // ---- 进行中的行动 ----
    ops.length
      ? h('div.intel__list', null,
        h('div.tech__queue-head.t-type', null, '进行中的行动'),
        ops.map((o) =>
          h('div.intel__mark', null,
            h('b.intel__mark-where', null, o.label),
            h('span.intel__mark-note.t-kai', null, o.note),
            h('span.intel__mark-days.t-num', { class: o.days_left <= 1 ? 'is-bad' : '' }, o.days_left <= 0 ? '今天收尾' : `还剩 ${o.days_left} 天`))))
      : null,
    // ---- 待判评估 ----
    pending.length
      ? pending.map((a) => {
        const band = assessmentBand(a);
        return h('div.asm', { class: a.state === 'verified' ? 'is-verified' : '' },
          h('div.asm__q.t-type', null, a.question),
          h('div.asm__claim', null, a.claim),
          h('div.asm__meta', null,
            h('span.asm__src', null, a.source_name),
            h('span.asm__conf', null, '可信度'),
            bandMeter(band, 2, BAND_LEVEL[band]),
            bandChip('', BAND_ZH[band], BAND_LEVEL[band])),
          h('div.asm__due', { class: a.days_left <= 1 ? 'is-today' : '' }, a.days_left <= 0 ? '今天到期' : `还剩 ${a.days_left} 天`),
          a.verdict ? h('p.asm__verdict.t-kai', null, a.verdict) : null,
          h('div.asm__acts', null,
            gatedAct('采信并下训令 · 1 小时', actGate, hoursLeft < 1 ? '这一段没有时间了' : '',
              '按这份情报下训令。是真的就占便宜，是假的就吃亏', 'btn--red',
              () => void store.send({ cmd: 'intel_decide', id: a.id, action: 'act' })),
            a.state === 'pending'
              ? gatedAct('核实 · 2 小时', verifyGate, hoursLeft < 2 ? '核实要 2 小时' : cap < 2 ? '核实要 2 点政权资本' : '',
                '花 2 小时与 2 点资本核实。核实本身也可能出错', 'btn--paper',
                () => void store.send({ cmd: 'intel_decide', id: a.id, action: 'verify' }))
              : null,
            a.state === 'pending'
              ? gatedAct('压下', doubtGate, hoursLeft < 1 ? '这一段没有时间了' : '',
                '先压下，等别的来源印证', 'btn--paper',
                () => void store.send({ cmd: 'intel_decide', id: a.id, action: 'doubt' }))
              : null,
            a.state === 'pending' ? slipButton('intel', a.id, '贴红签核实') : null));
      })
      : h('p.mpanel__empty.t-kai', null, '眼下没有需要你判断的情报。'),
    // ---- 已处理 ----
    done.length
      ? h('div.asm__done', null,
        h('div.tech__queue-head.t-type', null, '已处理'),
        done.map((a) =>
          h('div.asmdone', null,
            h('span.asmdone__q', null, a.question),
            h('span.asmdone__v.t-kai', null, a.verdict || a.claim))))
      : null,
    // ---- 双面间谍与 SOE ----
    h('div.intel__ops', null,
      h('div.intel__op', null,
        h('span', null, '双面间谍'),
        h('b.t-num', null, `${it.double_agents} 名`),
        h('span.mpanel__hint.t-kai', null, it.double_agents_lost ? `被识破 ${it.double_agents_lost} 名` : '每个月有机会给德国人喂假情报')),
      h('div.intel__op', null,
        h('span', null, '特别行动处'),
        h('span.intel__fund', { title: '经费宽裕程度' }, stepMeter(soe), h('b', null, STEP_ZH[soe] ?? '')),
        gatedAct('追加经费 · 3 点', fundGate, fundLocal,
          '追加经费：敌占区的破坏行动会更频繁', 'btn--paper',
          () => void store.send({ cmd: 'intel_fund', target: 'soe' }))),
      h('div.intel__op', null,
        h('span', null, '战果'),
        h('b.t-num', null, `对 ${it.correct_acted} / 错 ${it.wrong_acted}`),
        h('span.mpanel__hint.t-kai', null, it.missed ? `错失 ${it.missed} 次` : '按情报下对了几次训令'))),
    // ---- 来源 ----
    h('div.intel__sources', null,
      h('div.tech__queue-head.t-type', null, '情报来源'),
      it.sources.map((src) => {
        const rel = sourceReliabilityBand(src);
        const trust = sourceTrustBand(src);
        const steps = sourceFundingSteps(src);
        return h('div.isrc', null,
          h('div.isrc__top', null,
            h('span.isrc__name', null, src.name),
            bandChip('可靠', BAND_ZH[rel], BAND_LEVEL[rel])),
          h('p.isrc__note.t-kai', null, src.note),
          h('div.isrc__bars', null,
            h('span.t-type', null, '信任'), bandMeter(trust, 2, BAND_LEVEL[trust]), h('b.isrc__word', null, BAND_ZH[trust]),
            h('span.t-type', null, '经费'), stepMeter(steps), h('b.isrc__word', null, STEP_ZH[steps] ?? '')),
          gatedAct('追加经费 · 3 点', fundGate, fundLocal,
            '追加经费：更容易被选中递情报', 'btn--paper',
            () => void store.send({ cmd: 'intel_fund', target: src.id })));
      })),
  );
}

// 1945 竞选：首相也是候选人。历史上他赢了战争、输掉大选。
function campaignPanel(s: State): HTMLElement {
  const c = s.campaign;
  if (!c || !c.active) return sec('竞选', 'focus', '—', h('p.mpanel__empty.t-kai', null, '现在不是竞选期。'));
  const hoursLeft = s.hours_left ?? 0;
  const cap = s.headline.political_capital;
  const gap = c.need - c.support;
  const gaffe = gaffeBandOf(c);
  const gaffeZh = BAND_ZH[gaffe];
  const done = c.acted_today ? '今天已经跑过一场' : '';
  return sec('竞选', 'focus', `还剩 ${c.days_left} 天`,
    h('div.camp', null,
      h('div.camp__top', null,
        h('span.t-type', null, '竞选资本'),
        h('b.t-num', { class: gap <= 0 ? 'is-ok' : 'is-bad' }, c.support.toFixed(1)),
        h('span.t-kai', null, `/ 胜选线 ${c.need}`)),
      // 刻度条：62 是线
      h('div.camp__bar', null,
        h('div.camp__fill', { style: `width:${Math.min(100, Math.max(0, (c.support / 80) * 100))}%` }),
        h('div.camp__line', { style: `left:${(c.need / 80) * 100}%`, title: `胜选线 ${c.need}` })),
      h('p.mpanel__hint.t-kai', null,
        `按你这几年的执政记录（公众、下院、报界、战后愿景、国家意志），你"应当"拿到 ${c.target.toFixed(1)}。`
        + (gap > 0 ? `还差 ${gap.toFixed(1)}：去竞选。` : '已经在胜选线以上：别在最后几天说错话。')),
      h('div.camp__acts', null,
        gatedAct('竞选广播 · 2 小时 · 3 点', campaignGateOf(c, 'broadcast'),
          done || (hoursLeft < 2 ? '要 2 小时' : cap < 3 ? '要 3 点政权资本' : ''),
          `自大越高越容易说错话：眼下说错话的风险${gaffeZh}`, 'btn--red',
          () => void store.send({ cmd: 'campaign', kind: 'broadcast' })),
        gatedAct('走访选区 · 3 小时 · 2 点', campaignGateOf(c, 'tour'),
          done || (hoursLeft < 3 ? '要 3 小时' : cap < 2 ? '要 2 点政权资本' : ''),
          '稳，不会说错话', 'btn--paper',
          () => void store.send({ cmd: 'campaign', kind: 'tour' })),
        gatedAct('今天不说话 · 1 小时', campaignGateOf(c, 'silence'),
          done || (hoursLeft < 1 ? '要 1 小时' : ''),
          '不花资本，自大会降一点', 'btn--paper',
          () => void store.send({ cmd: 'campaign', kind: 'silence' }))),
      h('p.mpanel__hint.t-kai', null,
        `一天只能跑一场。越接近 72 越难再涨（天天握手刷不出大选）。`
        + `广播说错话的风险：${gaffeZh}——自大越高越容易（"某种形式的盖世太保"）。`)),
  );
}

function seaAirPanel(s: State): HTMLElement {
  const n = s.war.naval;
  const a = s.war.air;
  return sec('海空生命线', 'advance', `潜艇 ${n.u_boats} 艘`,
    statRow('商船吨位', `${n.tonnage.toFixed(1)} 百万吨`, Math.min(100, (n.tonnage / 25) * 100), levelOf(n.tonnage, 12, 18), spark(n.tonnage, 1, 'brass')),
    statRow('进口需求', `${n.import_need.toFixed(1)} / 周`, Math.min(100, n.import_need * 50), 'warn'),
    statRow('周沉没', `${n.sinkings_week.toFixed(2)} 百万吨`, Math.min(100, n.sinkings_week * 800), levelOf(100 - n.sinkings_week * 800), spark(n.sinkings_week, 2, 'red')),
    statRow('护航舰', `${n.escorts} 艘`, Math.min(100, n.escorts), 'ok'),
    statRow('战斗机', `${a.fighters} 架`, Math.min(100, a.fighters / 12), levelOf(a.fighters, 600, 900), spark(a.fighters, 3, 'green')),
    statRow('轰炸机', `${a.bombers} 架`, Math.min(100, a.bombers / 8), levelOf(a.bombers, 300, 500)),
    statRow('周损失', `${a.losses_week} 架`, Math.min(100, a.losses_week * 2), levelOf(100 - a.losses_week * 2)),
    statRow('制空权', `${Math.round(a.air_superiority * 100)}%`, a.air_superiority * 100, levelOf(a.air_superiority * 100), spark(a.air_superiority, 4, 'green')),
  );
}

function diploPanel(s: State): HTMLElement {
  const entries = Object.entries(s.war.diplomacy) as [string, number][];
  const acts = s.diplo_actions ?? [];
  const cap = s.headline.political_capital;
  return sec('外交与同盟', 'telegram', `${acts.length} 个行动`,
    h('div.diploacts', null, acts.map((a) => {
      const gate = diploGateOf(a);
      const local = a.locked ? '条件还不成熟' : a.cooldown > 0 ? `还要等 ${a.cooldown} 天` : cap < a.cost ? `要 ${a.cost} 点政权资本，现在不够` : '';
      // 后端说不行就原样亮出后端的理由；后端没表态（旧版本）才用本地门槛。
      const why = !gate.available ? (gate.reason || local || '现在做不了') : local;
      return h('button.diploact', {
        type: 'button',
        disabled: !!why,
        title: why || `成败取决于${DIPLO_ZH[a.target] ?? a.target}的态度`,
        onClick: () => void store.send({ cmd: 'diplo', id: a.id }),
      },
        h('span.diploact__name', null, a.name),
        h('span.diploact__meta', null,
          windowChip(a.window, s.time.phase),
          h('span.diploact__cost.t-num', null, a.cooldown > 0 ? `${a.cooldown} 天` : `${a.cost} 点`)),
        why ? h('span.diploact__why', null, why) : null);
    })),
    entries.map(([k, v]) =>
      h('div.diplo', null,
        h('span.diplo__k', null, DIPLO_ZH[k] ?? k),
        h('span.diplo__v.t-num', null, String(Math.round(v))),
        meter(v, levelOf(v)))));
}

/** 军工与科研（契约 24 §2.1）：上半区军工产线与 16% 民用红线，下半区科研立项。 */
function industryPanel(s: State): HTMLElement {
  return h('div.mgroup', null, productionPanel(s), researchPanel(s));
}

/** 首相亲决（契约 24 §2.1）：演说、视察、奇谋 + 大选态势。 */
function primePanel(s: State): HTMLElement {
  return h('div.mgroup', null, primeDeskPanel(s), campaignPanel(s));
}

function legend(mode: MapMode): HTMLElement {
  const codes = ['GBR', 'GER', 'FRA', 'ITA', 'SOV', 'USA', 'VIC', 'NEU'];
  if (mode === 'supply') {
    return h('div.maplegend', null,
      h('span.maplegend__title.t-label', null, '补给'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(63,127,166)' }), '充裕'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(201,162,74)' }), '紧张'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(163,34,26)' }), '断供'),
      h('span.maplegend__item', null, h('i.maplegend__line'), '前线'));
  }
  if (mode === 'force') {
    return h('div.maplegend', null,
      h('span.maplegend__title.t-label', null, '兵力'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(79,138,91)' }), '我方占优'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(201,162,74)' }), '争夺'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(163,34,26)' }), '敌方占优'),
      h('span.maplegend__item', null, h('i', { style: 'background:rgb(150,144,128)' }), '暂无驻军'),
      h('span.maplegend__item', null, h('i.maplegend__bubble'), '交战中的战线'));
  }
  return h('div.maplegend', null,
    h('span.maplegend__title.t-label', null, '控制者'),
    codes.map((c) => h('span.maplegend__item', null, h('i', { style: `background:${colorOf(c)}` }), COUNTRY_ZH[c] ?? c)),
    h('span.maplegend__item', null, h('i.maplegend__line'), '前线'),
    h('span.maplegend__item', null, h('i.maplegend__rope'), '航线'),
    h('span.maplegend__item', null, h('i.maplegend__bubble'), '交战'));
}

/** 每个标签上的角标：现在有几件事值得做（6 个标签各自聚合）。 */
function badgeOf(zh: string, s: State): { n: number; alert: boolean } {
  switch (zh) {
    case '战局与调防': {
      // 无驻军的战区没有可下的训令，不进角标。
      const weak = s.war.theaters.filter((t) => !t.foreign && !isTheaterVacant(t) && (t.morale < 0.45 || t.control < 0.45)).length;
      return { n: weak + deploymentOf(s).in_transit.length, alert: weak > 0 };
    }
    case '军工与科研': {
      const short = s.war.production.filter((p) => p.stock < p.need).length;
      const idle = Math.max(0, s.war.research.slots - s.war.research.active.length);
      return { n: short + idle, alert: short > 0 };
    }
    case '情报与暗战': {
      const pend = (s.intel?.assessments ?? []).filter((a) => a.state === 'pending').length;
      return { n: pend, alert: pend > 0 };
    }
    case '首相亲决': {
      const desk = deskOf(s);
      const ready = [desk.speech_cd <= 0, desk.inspect_cd <= 0].filter(Boolean).length;
      const c = s.campaign;
      const camp = c && c.active ? c.days_left : 0;
      return { n: ready + (camp > 0 ? 1 : 0), alert: !!c && c.active && c.support < c.need };
    }
    case '外交与同盟':
      return { n: (s.diplo_actions ?? []).filter((a) => diploGateOf(a).available && s.headline.political_capital >= a.cost).length, alert: false };
    default:
      return { n: 0, alert: false };
  }
}

export function MapRoom(): Component {
  const map = MapCanvas();
  const crisis = CrisisStrip();
  const side = h('aside.maproom__side', { hidden: true });
  let mode: MapMode = 'control';
  let focusedTheater: string | null = null;
  let theaterSeq = 0;
  /** 战报 / 要务的一键定位请求：序号变了就让地图飞过去。 */
  let lastFocusSeq = 0;
  map.onTheaterFocus((theaterId) => {
    focusedTheater = theaterId;
    theaterSeq++;
    // 地图聚焦不会触发 store 状态变化；直接同步抽屉卡片的选中态，保证点击后立刻描金边。
    for (const card of side.querySelectorAll<HTMLElement>('.theater')) {
      card.classList.toggle('is-focused', card.dataset.theater === theaterId);
    }
  });
  const legendBox = h('div.maplegend-box');
  const modeBtns = new Map<MapMode, HTMLElement>();
  const MODES: [MapMode, string, string][] = [
    ['control', '控制者', '按控制国着色'],
    ['supply', '补给', '按补给状态着色：蓝充裕 / 黄紧张 / 红断供'],
    ['force', '兵力', '按区域内我敌兵力比着色'],
  ];
  /** 战区卡片点击：地图定位并高亮后端下发的管辖地区（没有就按战区前缀兜底）。 */
  const focusTheaterCard = (t: Theater): void => {
    focusedTheater = t.id;
    theaterSeq++;
    const regions = theaterRegionsOf(t, store.state);
    if (regions.ids.length) map.focusRegions(regions.ids, t.id);
    else map.focusTheater(t.id);
  };
  // 底部 6 个高内聚标签（契约 24 §2.1）：战局与调防 / 军工与科研 / 海空生命线 / 情报与暗战 / 外交与同盟 / 首相亲决
  const TABS: [string, string, (s: State) => HTMLElement][] = [
    ['战局与调防', 'map', (s: State) => warPanel(s, focusTheaterCard, focusedTheater)],
    ['军工与科研', 'report', industryPanel],
    ['海空生命线', 'advance', seaAirPanel],
    ['情报与暗战', 'focus', intelPanel],
    ['外交与同盟', 'telegram', diploPanel],
    ['首相亲决', 'speech', primePanel],
  ];
  const rail = h('nav.maproom__rail', { role: 'tablist', 'aria-label': '战争事务' });
  const btns = new Map<string, { el: HTMLElement; badge: HTMLElement }>();
  for (const [zh, ico] of TABS) {
    const badge = h('span.maprail__badge.t-num', { hidden: true });
    const b = h('button.maprail__btn', {
      type: 'button',
      role: 'tab',
      title: `${zh}：点开或收起`,
      onClick: () => store.setUI({ mapTab: store.ui.mapTab === zh ? null : zh }),
    },
      h('span.maprail__icon', null, icon(ico)),
      h('span.maprail__label', null, zh),
      badge);
    btns.set(zh, { el: b, badge });
    rail.append(b);
  }

  // 缩放读数：点一下回到主视图
  const zoomLabel = h('button.maproom__zoom.t-num', { type: 'button', title: '当前缩放。点一下回到主视图', onClick: () => map.reset() }, '100%');
  map.onView((rel) => { zoomLabel.textContent = `${Math.round(rel * 100)}%`; });
  // 全屏：把顶栏、议程条、红盒子都收起来，地图占满整个窗口
  const fsBtn = h('button.btn.btn--sm.btn--paper', {
    type: 'button',
    title: '全屏地图。再按一次或按 Esc 退出',
    onClick: () => toggleFull(),
  }, icon('fullscreen'), '全屏');
  const toggleFull = (): void => {
    const on = document.documentElement.dataset.mapfull !== 'true';
    document.documentElement.dataset.mapfull = on ? 'true' : 'false';
    fsBtn.classList.toggle('is-on', on);
    syncSideTop();   // 全屏会收起危机条、挪动图例：抽屉的上下沿要重量一次
  };
  window.addEventListener('keydown', (ev) => {
    if (ev.key === 'Escape' && store.ui.battleFocusId) { store.closeBattle(); ev.preventDefault(); return; }
    // Esc 收起抽屉：标题栏本来就钉在最上面，再给一个不必找按钮的退路。
    // 浮层（战报、弹窗、结局）开着时先让给它们：战报面板自己藏在 .wb[hidden] 里，
    // 只看它有没有 hidden 属性会永远判成"开着"。
    const overlayOpen = (): boolean => {
      for (const d of document.querySelectorAll<HTMLElement>('[aria-modal="true"]'))
        if (!d.hidden && d.getClientRects().length > 0) return true;
      return false;
    };
    if (ev.key === 'Escape' && store.ui.mapTab && !isModalOpen() && !overlayOpen()) {
      store.setUI({ mapTab: null });
      ev.preventDefault();
      return;
    }
    if (ev.key === 'Escape' && document.documentElement.dataset.mapfull === 'true') { toggleFull(); ev.preventDefault(); }
    else if ((ev.key === 'f' || ev.key === 'F') && !ev.ctrlKey && !ev.metaKey && !ev.altKey && !ev.repeat) {
      const tag = (ev.target as HTMLElement | null)?.tagName;
      if (tag === 'INPUT' || tag === 'TEXTAREA' || tag === 'BUTTON') return;
      if (isModalOpen() || document.querySelector('[aria-modal="true"]:not([hidden])')) return;
      toggleFull();
    }
  });

  let lastTab: string | null = null;
  let boxWasOpen = false;
  const tools = h('div.maproom__tools', null,
        h('button.btn.btn--sm.btn--paper', { title: '放大（＋）', onClick: () => map.zoomBy(1.25) }, '＋'),
        h('button.btn.btn--sm.btn--paper', { title: '缩小（－）', onClick: () => map.zoomBy(0.8) }, '－'),
        h('button.btn.btn--sm.btn--paper', { title: '回到主视图（0）', onClick: () => map.reset() }, '复位'),
        zoomLabel,
        fsBtn,
        h('span.maproom__sep'),
        ...MODES.map(([m, zh, tip]) => {
          const b = h('button.btn.btn--sm.btn--paper', {
            title: tip,
            onClick: () => { mode = m; map.setMode(m); for (const [k, el] of modeBtns) el.classList.toggle('is-on', k === m); legendBox.replaceChildren(legend(m)); },
          }, zh);
          modeBtns.set(m, b);
          return b;
        }),
        h('span.maproom__sep'),
        ...([['北大西洋', ['sea_atlantic', 'sea_norwegian', 'uk_', 'eire']], ['不列颠', ['uk_', 'eire']], ['西欧', ['fr_', 'be_', 'nl_', 'de_', 'lu', 'ch']], ['地中海', ['sea_med', 'it_', 'gr_', 'mt', 'gi', 'cy', 'tn', 'dz', 'ly_']], ['中东高加索', ['eg_', 'sy', 'pa', 'iq', 'ir', 'tr_', 'su_caucasus']], ['苏联纵深', ['su_']]] as [string, string[]][]).map(([zh, pre]) =>
          h('button.btn.btn--sm.btn--paper', { title: `聚焦：${zh}`, onClick: () => map.focusOn(pre) }, zh)));
  const stage = h('div.maproom__stage', null, tools, crisis.el, map.el, legendBox);
  // 战地指挥卡浮在地图上（放进地图容器里，不占抽屉的网格列）
  const battleCard = h('div.battlecard', { hidden: true });
  map.el.append(battleCard);
  const el = h('div.maproom', null, rail, stage, side);

  // 抽屉从指挥条下沿开始铺：工具栏与危机条（含 V4 的战况牌）永远完整可读，抽屉只浮在地图上。
  // 全屏时危机条是隐藏的（量不到高度），改用工具栏的下沿；底边让出图例条，免得最后一行被图例压住。
  const syncSideTop = (): void => {
    const base = el.getBoundingClientRect();
    if (base.height < 1) return;
    const bottom = Math.max(crisis.el.getBoundingClientRect().bottom, tools.getBoundingClientRect().bottom) - base.top;
    el.style.setProperty('--mapstrip-bottom', `${Math.max(0, Math.round(bottom))}px`);
    el.style.setProperty('--legend-h', `${Math.round(legendBox.getBoundingClientRect().height)}px`);
  };
  if (typeof ResizeObserver !== 'undefined') {
    const ro = new ResizeObserver(syncSideTop);
    ro.observe(crisis.el);
    ro.observe(tools);
    ro.observe(legendBox);
  }
  window.addEventListener('resize', syncSideTop);

  /** 战地指挥卡：完整交战详情 + 后端下发的战地干预按钮。 */
  function battleCardOf(b: ActiveBattle): HTMLElement {
    const progress = battleProgressOf(b);
    const kindZh = b.kind === 'sea' ? '海战' : b.kind === 'air' ? '空战' : '陆战';
    const allied = typeof b.allied_power === 'number' && Number.isFinite(b.allied_power) ? Math.round(b.allied_power) : null;
    const axis = typeof b.axis_power === 'number' && Number.isFinite(b.axis_power) ? Math.round(b.axis_power) : null;
    const mods = Array.isArray(b.modifiers) ? b.modifiers.filter((m) => typeof m === 'string' && m) : [];
    const acts = battleInterventionsOf(b);
    const off = acts.filter((x) => !x.enabled);
    return h(
      'div.battlecard__panel.paper',
      { role: 'dialog', 'aria-label': `${b.region_name}战地指挥` },
      h('header.battlecard__head', null,
        h('div.battlecard__titles', null,
          h('span.battlecard__kicker.t-type', null, `${kindZh} · ${b.theater_name ?? ''}战区`),
          h('h3.battlecard__title', null, b.region_name),
          b.status_zh ? h('span.battlecard__status', null, b.status_zh) : null),
        h('button.battlecard__x', { type: 'button', 'aria-label': '关闭战地指挥卡', title: '关闭（Esc）', onClick: () => store.closeBattle() }, icon('close'))),
      h('div.battlecard__body', null,
        h('div.battlecard__sides', null,
          h('div.battlecard__side.battlecard__side--axis', null,
            h('i', null, '攻'), h('b', null, b.attacker_name || '敌军'), axis !== null ? h('span.t-num', null, String(axis)) : null),
          h('div.battlecard__vs.t-num', null, `${Math.round(progress)}%`),
          h('div.battlecard__side.battlecard__side--allied', null,
            h('i', null, '守'), h('b', null, b.defender_name || '我军'), allied !== null ? h('span.t-num', null, String(allied)) : null)),
        h('div.battlecard__bar', null, h('i', { style: `width:${progress}%` }), h('span.t-num', null, `我军推进 ${Math.round(progress)}%`)),
        h('div.battlecard__losses', null,
          b.allied_loss_today ? h('span.battlecard__loss', null, h('i', null, '我军今日'), b.allied_loss_today) : null,
          b.axis_loss_today ? h('span.battlecard__loss', null, h('i', null, '敌军今日'), b.axis_loss_today) : null),
        mods.length ? h('div.battlecard__mods', null, mods.map((m) => h('span.battlecard__mod', { class: modifierDir(m) === 'up' ? 'is-up' : undefined }, m))) : null,
        b.note ? h('p.battlecard__note.t-kai', null, b.note) : null,
        h('div.battlecard__acts', null,
          acts.map((x) => h('button.btn.btn--sm.btn--red.battlecard__act', {
            type: 'button',
            disabled: !x.enabled,
            title: x.enabled ? `${x.cost_zh}｜${x.effect_zh}` : x.reason || '现在用不了',
            onClick: () => void store.send({ cmd: 'battle_intervene', battle_id: battleIdOf(b), theater_id: b.theater_id ?? '', action: x.id }),
          },
            h('b.battlecard__act-name', null, x.label),
            x.cost_zh ? h('span.battlecard__act-cost', null, x.cost_zh) : null,
            x.effect_zh ? h('span.battlecard__act-effect.t-kai', null, x.effect_zh) : null))),
        off.length ? h('p.battlecard__why.t-kai', null, off.map((x) => `${x.label}：${x.reason || '现在用不了'}`).join('；')) : null),
    );
  }

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      map.update();
      crisis.update();
      if (store.ui.mapFocusSeq !== lastFocusSeq) {
        lastFocusSeq = store.ui.mapFocusSeq;
        if (store.ui.mapFocusRegion) map.focusRegion(store.ui.mapFocusRegion);
      }
      stage.classList.toggle('has-crisis', !crisis.el.hidden);
      syncSideTop();
      if (!legendBox.firstChild) { legendBox.replaceChildren(legend(mode)); for (const [k, b] of modeBtns) b.classList.toggle('is-on', k === mode); }
      const open = normalizeMapTab(store.ui.mapTab);
      // 抽屉打开时：工具栏让出右侧（否则"西欧""东线"会被抽屉盖住）
      el.classList.toggle('has-side', !!open);
      for (const [zh, b] of btns) {
        b.el.classList.toggle('is-on', zh === open);
        b.el.setAttribute('aria-selected', String(zh === open));
        const g = badgeOf(zh, s);
        b.badge.hidden = g.n <= 0;
        b.badge.textContent = String(g.n);
        b.badge.classList.toggle('is-alert', g.alert);
        if (zh === '首相亲决') {
          const desk = deskOf(s);
          const ready = [desk.speech_cd <= 0, desk.inspect_cd <= 0].filter(Boolean).length;
          const cooling = Math.max(desk.speech_cd, desk.inspect_cd);
          b.badge.hidden = false;
          b.badge.textContent = ready === 2 ? '可用' : ready === 1 ? '1可用' : `${cooling}天`;
          b.badge.classList.toggle('is-ready', ready > 0);
          b.badge.classList.toggle('is-cooling', ready === 0);
          b.el.title = `首相亲决：演说${desk.speech_cd > 0 ? `冷却 ${desk.speech_cd} 天` : '可用'}，视察${desk.inspect_cd > 0 ? `冷却 ${desk.inspect_cd} 天` : '可用'}`;
        }
      }
      const def = TABS.find((t) => t[0] === open);
      side.hidden = !def;
      // 抽屉每次状态刷新都会整块重建：滚动位置要自己接住，否则读一份长清单会被反复弹回顶部
      const tabChanged = open !== lastTab;
      const bodyEl = side.querySelector<HTMLElement>('.maproom__side-body');
      const keepScroll = tabChanged ? 0 : (bodyEl?.scrollTop ?? 0);
      // 抽屉一开，红盒子就收成窄条：地图不能被两边夹成一条。抽屉关掉再放开。
      if (tabChanged) {
        if (open && store.ui.redboxOpen) { boxWasOpen = true; store.setUI({ redboxOpen: false }); }
        else if (!open && boxWasOpen) { boxWasOpen = false; store.setUI({ redboxOpen: true }); }
        lastTab = open;
      }
      // 标题栏钉在抽屉顶上，关闭按钮永远看得见；只有下面的正文滚动
      memo(side, `${open}|${s.rev}|${draftSeq}|${primeDeskSeq()}|${theaterSeq}|${depSeq}`, () => (def
        ? [
          h('header.maproom__side-head', null,
            h('h3.maproom__side-title', null, def[0]),
            h('button.maproom__x', { type: 'button', 'aria-label': '收起面板', title: '收起（Esc）', onClick: () => store.setUI({ mapTab: null }) }, icon('close'))),
          h('div.maproom__side-body', null, def[2](s)),
        ]
        : []));
      const nextBody = side.querySelector<HTMLElement>('.maproom__side-body');
      if (!tabChanged && nextBody) nextBody.scrollTop = keepScroll;
      // 战地指挥卡：地图标徽 / 战报「直达战场」点开后浮在地图上，可一键干预（契约 24 B6）
      const bid = store.ui.battleFocusId;
      const battle = bid ? battleOf(s, bid) : null;
      battleCard.hidden = !battle;
      if (battle) memo(battleCard, `${bid}|${s.rev}|${store.ui.battleFocusSeq}`, () => [battleCardOf(battle)]);
      // 抽屉现在是网格里的一列，舞台自己会变窄：主视图在剩下的区域里居中
      map.setInset(0);
    },
  };
}
