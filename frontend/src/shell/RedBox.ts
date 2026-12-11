// 红盒子：首相的日常。里面有三类东西，分开摆：
//   1) 待批呈文（options 非空）：大臣、指挥官、医生递上来的请示。直接批示，逾期有后果。
//   2) 待拆场景（scene 非空）：火漆封着的一份文件，点「拆阅」才打开——要花小时。
//   3) 已读简报（读过、没场景、没选项）：密电正文，展开就能看全文。
// 批示与拆阅都要花小时——这一段的小时数由作息决定，用完就只能推进到下一段。
//
// V4：彻底废除自相矛盾的「交阁员办」外壳。执行类政务呈文只留一个开关——贴一张
// 「本日办结」红签（每天 2 张，−1 红签 · −1 资本，强推加速）；每个选项明牌写出谁赞成、谁反对，
// 以及丘吉尔当下心境的共振（正合心意 / 违背脾气憋火）。
import type { BoxItem, BoxOption, State } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { icon, BOX_KIND_ICON } from '../ui/icons';
import { kindZh, parseDate } from '../util/format';
import {
  SLIP_COST_CAPITAL, TONE_ZH, actionSlipsOf, allowsActionSlip, impactsOf, optionDisabledOf, optionMoodOf,
  optionSidesOf, optionToneOf, slipBlockReason,
} from '../util/v2';

function shortDate(iso: string): string {
  const p = parseDate(iso);
  return `${p.month}月${p.day}日`;
}

type Kind = 'submission' | 'scene' | 'brief';

function kindOf(b: BoxItem): Kind {
  if (b.options && b.options.length && b.requires_decision !== false) return 'submission';
  if (b.scene) return 'scene';
  return 'brief';
}

/** 期限徽章：剩余天数，今天到期标红 */
function dueBadge(item: BoxItem): HTMLElement | null {
  const left = item.days_left ?? -1;
  if (left < 0) return null;
  const cls = left <= 0 ? 'is-today' : left <= 1 ? 'is-soon' : '';
  const text = left <= 0 ? '今天到期' : `还剩 ${left} 天`;
  return h('span.file__due', { class: cls, title: `期限：${item.due}` }, icon('clock'), text);
}

/** 火漆印章：未读时带呼吸。 */
function seal(item: BoxItem): HTMLElement {
  return h('span.file__seal', { class: item.read ? 'is-read' : 'is-unread', 'aria-hidden': 'true' }, h('span.file__seal-core', null, item.urgent ? '急' : '密'));
}

function cardHead(item: BoxItem): HTMLElement {
  return h(
    'div.file__top',
    null,
    h('span.file__kind', null, icon(BOX_KIND_ICON[item.kind] ?? 'report'), h('span.t-type', null, kindZh(item.kind))),
    h('span.file__date.t-type', null, shortDate(item.date)),
  );
}

/** 展开 / 收起一张卡（不触发拆阅）。 */
function toggleSelect(item: BoxItem): void {
  store.setUI({ selectedBox: store.ui.selectedBox === item.id ? null : item.id });
}

function keyToggle(item: BoxItem): (ev: KeyboardEvent) => void {
  return (ev: KeyboardEvent) => {
    if (ev.target !== ev.currentTarget) return;
    if (ev.key === 'Enter' || ev.key === ' ') {
      ev.preventDefault();
      toggleSelect(item);
    }
  };
}

interface Ctx {
  selected: string | null;
  hoursLeft: number;
  capital: number;
  busy(id: string): boolean;
  anyBusy: boolean;
  note: Map<string, string>;
  state: State;
  open(item: BoxItem): void;
  slipOf(item: BoxItem): boolean;
  setSlip(item: BoxItem, on: boolean): void;
  decide(item: BoxItem, option: BoxOption, slip: boolean): void;
}

/** 效果胶囊：正向收益墨绿、代价警报红、中性黄铜金（契约 24 §3.1）。 */
function optionImpacts(o: BoxOption, item: BoxItem): HTMLElement | null {
  const list = impactsOf(o, item);
  if (!list.length) return null;
  return h(
    'span.subopt__impacts',
    { 'aria-label': '这一手的实际效果' },
    list.map((it) =>
      h(
        'span.impact',
        { dataset: { dir: it.dir } },
        h('i.impact__dir', { 'aria-hidden': 'true' }, it.dir === 'up' ? '▲' : it.dir === 'down' ? '▼' : '◆'),
        h('span.impact__text', null, it.text),
      ),
    ),
  );
}

/** 一个选项的明牌：赞成阵营（绿）/ 反对阵营（红）/ 性格倾向 / 心境共鸣。 */
function optionSides(o: BoxOption, item: BoxItem, s: State): HTMLElement {
  const sides = optionSidesOf(o, item);
  const mood = optionMoodOf(o, item, s);
  const tone = optionToneOf(o, item);
  return h(
    'span.subopt__sides',
    null,
    sides.pros.length ? h('span.side.side--pro', { title: '赞成这一手的人' }, h('i', null, '赞成'), sides.pros.join('、')) : null,
    sides.cons.length ? h('span.side.side--con', { title: '反对这一手的人' }, h('i', null, '反对'), sides.cons.join('、')) : null,
    h('span.side.side--tone', { title: '这一手的性格倾向' }, TONE_ZH[tone]),
    mood.fit === 'neutral'
      ? null
      : h(
          'span.moodfit',
          { dataset: { fit: mood.fit }, title: mood.fit === 'match' ? '顺着我此刻的脾气：解压、涨斗志' : '违着我此刻的脾气：憋火、涨压' },
          h('i', null, '心境'),
          mood.note || (mood.fit === 'match' ? '正合心意 · 痛快解压' : '违背脾气 · 忍下来会憋火涨压'),
        ),
  );
}

/** 「本日办结」红签开关：只有执行类政务呈文才有；红签用完或资本不足时禁用并写清原因。 */
function slipToggle(item: BoxItem, ctx: Ctx): HTMLElement {
  const on = ctx.slipOf(item);
  const reason = slipBlockReason(ctx.state, item);
  const blocked = !!reason;
  return h(
    'div.slipbox',
    { dataset: { on: String(on && !blocked) } },
    h(
      'label.slipbox__row',
      { title: reason ?? '贴一张「本日办结」红签：这一手的收益与危机推进都被强行放大' },
      h('input.slipbox__cb', {
        type: 'checkbox',
        checked: on && !blocked,
        disabled: blocked,
        onChange: (ev: Event) => {
          ev.stopPropagation();
          ctx.setSlip(item, (ev.target as HTMLInputElement).checked);
        },
        onClick: (ev: Event) => ev.stopPropagation(),
      }),
      h('span.slipbox__tag', null, '本日办结'),
      h('span.slipbox__text', null, `贴「本日办结」红签（−1 红签 · −${SLIP_COST_CAPITAL} 资本，强推加速）`),
    ),
    blocked ? h('p.slipbox__why.t-kai', null, reason) : null,
  );
}

function submissionCard(item: BoxItem, ctx: Ctx): HTMLElement {
  const open = ctx.selected === item.id;
  const need = item.hours ?? 1;
  const noTime = ctx.hoursLeft < need;
  const canSlip = allowsActionSlip(item);
  const slip = canSlip && ctx.slipOf(item);
  const timeBlocked = noTime;
  const busy = ctx.busy(item.id);
  return h(
    'article.file.paper.file--submission',
    {
      class: [open ? 'is-open' : '', item.urgent ? 'is-urgent' : '', item.read ? 'is-read' : 'is-unread', slip ? 'is-slip' : ''].filter(Boolean).join(' '),
      tabindex: '0',
      role: 'group',
      'aria-label': item.title,
      dataset: { id: item.id, kind: 'submission' },
      onClick: () => toggleSelect(item),
      onKeydown: keyToggle(item),
    },
    seal(item),
    cardHead(item),
    h('h3.file__title', null, item.title),
    h('div.file__from', null, item.from),
    open && canSlip ? slipToggle(item, ctx) : null,
    open ? h('div.file__body.t-kai', null, (item.body ?? item.preview).split('\n').map((line) => h('p', null, line))) : null,
    h(
      'div.file__marks',
      null,
      item.urgent ? h('span.stamp', null, '紧急') : null,
      h('span.chip.chip--decision', null, icon('decision'), '待批示'),
      dueBadge(item),
      h('span.file__hours', { class: timeBlocked ? 'is-out' : '', title: '常规批示这份文件要花的小时' }, icon('clock'), `${need} 小时`),
    ),
    open
      ? h(
          'div.file__options',
          { dataset: { slip: String(slip) } },
          (item.options ?? []).map((o) => {
            const off = optionDisabledOf(o);
            return h(
              'button.subopt',
              {
                type: 'button',
                class: off.disabled ? 'is-disabled' : undefined,
                disabled: timeBlocked || busy || ctx.anyBusy || off.disabled,
                'aria-disabled': off.disabled ? 'true' : undefined,
                'aria-busy': busy ? 'true' : undefined,
                title: off.disabled
                  ? off.reason
                  : timeBlocked
                    ? `这一段只剩 ${ctx.hoursLeft} 小时，不够批示这份文件`
                    : o.hint,
                onClick: (ev: Event) => {
                  ev.stopPropagation();
                  if (off.disabled) return;
                  ctx.decide(item, o, slip);
                },
              },
              h('span.subopt__label', null, o.label),
              o.hint ? h('span.subopt__hint.t-kai', null, o.hint) : null,
              optionImpacts(o, item),
              optionSides(o, item, ctx.state),
              off.disabled ? h('span.subopt__why.t-kai', null, icon('warning'), h('span', null, off.reason)) : null,
            );
          }),
          timeBlocked
            ? h('p.file__notime.t-kai', null, `这一段只剩 ${ctx.hoursLeft} 小时，不够批示（要 ${need} 小时）。推进到下一段，或者去书房把作息改一改。`)
            : null,
          slip ? h('p.file__slipnote.t-kai', null, '红签已经贴上：这一手会被强行放大——收益与危机推进都更猛，主管阁员会记恨，压力也会涨。') : null,
        )
      : null,
  );
}

function sceneCard(item: BoxItem, ctx: Ctx): HTMLElement {
  const open = ctx.selected === item.id;
  const need = item.hours ?? 1;
  const noTime = ctx.hoursLeft < need;
  const busy = ctx.busy(item.id);
  const note = ctx.note.get(item.id);
  return h(
    'article.file.file--scene',
    {
      class: [open ? 'is-open' : '', item.urgent ? 'is-urgent' : '', item.read ? 'is-read' : 'is-unread'].filter(Boolean).join(' '),
      tabindex: '0',
      role: 'group',
      'aria-label': item.title,
      dataset: { id: item.id, kind: 'scene' },
      onClick: () => toggleSelect(item),
      onKeydown: keyToggle(item),
    },
    h('span.file__wax', { 'aria-hidden': 'true' }, h('span.file__wax-core', null, '封')),
    cardHead(item),
    h('h3.file__title', null, item.title),
    h('div.file__from', null, item.from),
    open ? h('p.file__preview.t-kai', null, item.preview) : null,
    h(
      'div.file__marks',
      null,
      item.urgent ? h('span.stamp', null, '紧急') : null,
      h('span.chip.chip--scene', null, icon('quill'), item.read ? '已拆阅' : '待拆场景'),
      h('span.file__hours', { class: noTime ? 'is-out' : '' }, icon('clock'), `${need} 小时`),
    ),
    h(
      'div.file__acts',
      null,
      h(
        'button.btn.btn--brass.file__open',
        {
          type: 'button',
          disabled: busy || ctx.anyBusy,
          'aria-busy': busy ? 'true' : undefined,
          title: noTime ? `这一段只剩 ${ctx.hoursLeft} 小时` : '拆开火漆，读这份文件',
          onClick: (ev: Event) => {
            ev.stopPropagation();
            ctx.open(item);
          },
        },
        busy ? '拆封中……' : item.read ? '再读一遍' : '拆阅',
        h('span.btn__icon', null, icon(busy ? 'clock' : 'arrow')),
      ),
      note ? h('p.file__notime.t-kai', { class: 'is-alert' }, note) : null,
      noTime && !note ? h('p.file__notime.t-kai', null, `这一段只剩 ${ctx.hoursLeft} 小时，不够拆阅（要 ${need} 小时）。推进到下一段再来。`) : null,
    ),
  );
}

function briefCard(item: BoxItem, ctx: Ctx): HTMLElement {
  const open = ctx.selected === item.id;
  const body = item.body ?? item.preview;
  const long = body.length > 46;
  return h(
    'article.file.paper.file--brief',
    {
      class: [open ? 'is-open' : '', item.read ? 'is-read' : 'is-unread'].filter(Boolean).join(' '),
      tabindex: '0',
      role: 'group',
      'aria-label': item.title,
      dataset: { id: item.id, kind: 'brief' },
      onClick: () => toggleSelect(item),
      onKeydown: keyToggle(item),
    },
    seal(item),
    cardHead(item),
    h('h3.file__title', null, item.title),
    h('div.file__from', null, item.from),
    open
      ? h('div.file__body.t-kai', null, body.split('\n').map((line) => h('p', null, line)))
      : h('p.file__preview.file__preview--clamp.t-kai', null, item.preview),
    h(
      'div.file__marks',
      null,
      item.urgent ? h('span.stamp', null, '紧急') : null,
      h('span.chip', null, icon('read'), item.read ? '已读简报' : '未读简报'),
      long ? h('span.file__more', null, open ? '收起' : '展开全文') : null,
    ),
  );
}

const GROUPS: { kind: Kind; zh: string; en: string; hint: string }[] = [
  { kind: 'submission', zh: '待批呈文', en: 'FOR DECISION', hint: '大臣递上来的请示，批示要花小时，逾期有后果。' },
  { kind: 'scene', zh: '待拆场景', en: 'SEALED', hint: '火漆封着的文件，点「拆阅」才打开。' },
  { kind: 'brief', zh: '已读简报', en: 'READ', hint: '读过的密电与简报，点开看全文。' },
];

export function RedBox(): Component {
  const head = h('header.redbox__head');
  const list = h('div.redbox__list');
  const foot = h('footer.redbox__foot.t-kai');
  const rail = h('button.redbox__rail', { type: 'button', 'aria-label': '展开红盒子' }, h('span.redbox__rail-icon', null, icon('box')), h('span.redbox__rail-count.t-num', null, '0'), h('span.redbox__rail-label', null, '红盒子'));
  const el = h('aside.redbox.is-collapsed', { 'aria-label': '红盒子' }, rail, head, list, foot);
  let collapsed = true;
  // 在飞的请求用集合管：一个字符串会被第二个请求覆盖，第一个回来时又把"忙"清掉，
  // 于是同一份文件能被连点两次（后端按顺序办，第二次多半报错，但界面已经乱了）。
  const inflight = new Set<string>();
  let noteSeq = 0;
  let slipSeq = 0;
  let scrolledBox: string | null = null;
  const notes = new Map<string, string>();
  /** 每份呈文是否贴了「本日办结」红签（本地开关，提交时才发给后端）。 */
  const slips = new Map<string, boolean>();
  const setCollapsed = (v: boolean): void => {
    collapsed = v;
    el.classList.toggle('is-collapsed', v);
    rail.setAttribute('aria-label', v ? '展开红盒子' : '收起红盒子');
  };
  rail.addEventListener('click', () => store.setUI({ redboxOpen: collapsed }));
  head.addEventListener('click', (ev) => {
    if ((ev.target as HTMLElement).closest('button')) return;
    store.setUI({ redboxOpen: false });
  });

  /** 拆阅：先看小时够不够，再发 open_box；失败把原因写在这张卡上。 */
  async function open(item: BoxItem): Promise<void> {
    const s = store.state;
    const need = item.hours ?? 1;
    const left = s?.hours_left ?? 0;
    if (left < need) {
      const msg = `这一段只剩 ${left} 小时，不够拆阅（要 ${need} 小时）。推进到下一段，或者去书房把作息改一改。`;
      notes.set(item.id, msg);
      noteSeq++;
      store.pushToast('这一段剩余时间不足', 'error');
      render();
      return;
    }
    if (inflight.size) return;   // 一次只办一件
    inflight.add(item.id);
    notes.delete(item.id);
    noteSeq++;
    render();
    const ok = await store.openBox(item);
    inflight.delete(item.id);
    noteSeq++;
    // 失败原因用后端原话：写死成"剩余时间不足"会把别的错因（文件已不在、状态变了）说错
    if (!ok) notes.set(item.id, store.lastError ?? (store.state?.box.some((b) => b.id === item.id) ? '拆不开：后端没有说明原因。' : '这份文件已经不在盒子里了。'));
    render();
  }

  function slipOf(item: BoxItem): boolean {
    if (!allowsActionSlip(item)) return false;
    if (slipBlockReason(store.state, item)) return false;
    return slips.get(item.id) === true;
  }

  function setSlip(item: BoxItem, on: boolean): void {
    if (!allowsActionSlip(item)) return;
    slips.set(item.id, on);
    slipSeq++;
    render();
  }

  async function decide(item: BoxItem, option: BoxOption, slip: boolean): Promise<void> {
    const finalSlip = slip && allowsActionSlip(item) && !slipBlockReason(store.state, item);
    if (inflight.size) return;   // 一次只办一件
    inflight.add(item.id);
    noteSeq++;
    render();
    const ok = await store.send({
      cmd: 'decide_box',
      box: item.id,
      option: option.id,
      action_slip: finalSlip,
      style: finalSlip ? 'push' : 'normal',
    });
    inflight.delete(item.id);
    if (ok) slips.delete(item.id);
    noteSeq++;
    slipSeq++;
    render();
  }

  function build(s: State, sel: string | null, hoursLeft: number): HTMLElement[] {
    const items = s.box;
    if (!items.length) {
      return [
        h(
          'div.redbox__empty',
          null,
          h('span.redbox__empty-icon', null, icon('quill')),
          h('p.t-kai', null, '盒子是空的。'),
          h('p.t-kai.t-ink-dim', null, '推进到下一段，大臣们会把新的请示递上来。'),
        ),
      ];
    }
    const ctx: Ctx = {
      selected: sel, hoursLeft, capital: s.headline.political_capital,
      busy: (id: string) => inflight.has(id), anyBusy: inflight.size > 0, note: notes, state: s,
      open: (it) => void open(it), slipOf, setSlip, decide: (it, option, slip) => void decide(it, option, slip),
    };
    const sort = (a: BoxItem, b: BoxItem): number => {
      const pa = (a.urgent ? 0 : 10) + (a.days_left ?? 99);
      const pb = (b.urgent ? 0 : 10) + (b.days_left ?? 99);
      return pa - pb;
    };
    return GROUPS.map((g) => {
      const group = items.filter((b) => kindOf(b) === g.kind).sort(sort);
      if (!group.length) return null;
      return h(
        'section.redbox__group',
        { dataset: { kind: g.kind } },
        h(
          'header.redbox__group-head',
          null,
          h('span.redbox__group-title', null, g.zh),
          h('span.redbox__group-en.t-type', null, g.en),
          h('span.redbox__group-n.t-num', null, String(group.length)),
        ),
        group.map((b) => (g.kind === 'submission' ? submissionCard(b, ctx) : g.kind === 'scene' ? sceneCard(b, ctx) : briefCard(b, ctx))),
      );
    }).filter((x): x is HTMLElement => !!x);
  }

  function render(): void {
    const s = store.state;
    if (!s) return;
    const unread = s.box.filter((b) => !b.read).length;
    const pendingN = s.box.filter((b) => b.requires_decision).length;
    const sealedN = s.box.filter((b) => kindOf(b) === 'scene' && !b.read).length;
    const hoursLeft = s.hours_left ?? 0;
    const hoursTotal = s.hours_phase_total ?? 0;
    const slipsLeft = actionSlipsOf(s);
    const rc = rail.querySelector('.redbox__rail-count');
    if (rc) rc.textContent = String(pendingN || unread);
    rail.classList.toggle('is-alert', pendingN > 0);
    rail.classList.toggle('is-unread', unread > 0);
    // 有待决件时自动展开一次
    if (pendingN > 0 && collapsed && !el.dataset.autoShown) { el.dataset.autoShown = '1'; store.setUI({ redboxOpen: true }); }
    const want = store.ui.redboxOpen;
    if (want === collapsed) setCollapsed(!want);
    const items = s.box;
    const urgent = items.filter((b) => b.urgent).length;
    const dueToday = items.filter((b) => (b.days_left ?? -1) === 0).length;

    memo(head, `${pendingN}|${sealedN}|${unread}|${urgent}|${dueToday}|${items.length}|${slipsLeft.left}/${slipsLeft.max}`, () => [
      h('span.redbox__seal', { 'aria-hidden': 'true' }, h('span.redbox__seal-core', null, icon('box'))),
      h('div.redbox__titles', null, h('h2.redbox__title', null, '红盒子'), h('span.redbox__en.t-type', null, 'RED BOX')),
      h(
        'div.redbox__badges',
        null,
        h(
          'span.redbox__slips',
          { class: slipsLeft.left > 0 ? '' : 'is-out', title: '「本日办结」红签：每天 2 张，可贴在政务呈文、产线、科研、提案或情报上强推加速' },
          h('span.redbox__slips-k', null, '本日办结'),
          h('b.t-num', null, `${slipsLeft.left}/${slipsLeft.max}`),
        ),
        h('span.redbox__badge', { class: pendingN ? 'is-alert' : '', title: '等你批示的呈文' }, h('span.t-num', null, String(pendingN)), '待批'),
        h('span.redbox__badge', { class: sealedN ? 'is-warn' : '', title: '火漆未拆的场景' }, h('span.t-num', null, String(sealedN)), '待拆'),
        h('span.redbox__badge', { class: dueToday ? 'is-alert' : '', title: '今天到期的呈文' }, h('span.t-num', null, String(dueToday)), '到期'),
      ),
    ]);

    const sel = store.ui.selectedBox;
    for (const id of [...slips.keys()]) if (!items.some((b) => b.id === id && b.requires_decision !== false)) slips.delete(id);
    memo(list, `${items.map((b) => `${b.id}:${b.read}:${b.urgent}:${b.days_left ?? ''}:${b.options?.length ?? 0}:${b.scene ? 1 : 0}`).join('|')}|${sel}|${hoursLeft}|${s.headline.political_capital}|${slipsLeft.left}|${[...inflight].join(',')}|${noteSeq}|${slipSeq}`, () => build(s, sel, hoursLeft));

    // 点开的那份要能看见：只在选中项变化时滚到可视区
    if (sel !== scrolledBox) {
      scrolledBox = sel;
      if (sel) {
        const opened = list.querySelector<HTMLElement>(`.file[data-id="${CSS.escape(sel)}"]`);
        opened?.scrollIntoView({ block: 'nearest', behavior: 'smooth' });
      }
    }

    memo(foot, `${items.length}|${pendingN}|${hoursLeft}|${hoursTotal}|${s.box_full ? 1 : 0}`, () => [
      h('span', null,
        items.length ? `${items.length} 份文件 · ${pendingN} 份等你批示` : '今日无文件',
        s.box_full
          ? h('span.redbox__full', { title: '待决件满 8 份：新的呈文递不进来。先批掉或拆阅几份。' }, ' · 已满，新呈文停递')
          : null),
      h(
        'span.redbox__hours',
        { class: hoursLeft <= 0 ? 'is-out' : '', title: '这一段还能用来办公的小时数。作息里把时间排给工作，这里就多。' },
        icon('clock'),
        `这一段还剩 ${hoursLeft} / ${hoursTotal} 小时`,
      ),
    ]);
  }

  return { el, update: render };
}