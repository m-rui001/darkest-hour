// 查特韦尔：家庭与人物。家人卡、人物线、柯尔维尔日记、宠物与日常、家庭和睦度。
//
// 关键约束：点击一张卡只做**局部状态更新**——切换那张卡的展开类与 body 的 hidden，
// 绝不 `el.dataset.sig = ''` 全量销毁重建（那会让整页一闪、滚动条跳回顶部）。
// 只有后端状态真的变了（rev / 人物数值 / 动作可用性）才整列重画，并且重画前后保存并恢复 scrollTop。
import type { Person, State } from '../types';
import type { Component } from '../store';
import { store } from '../store';
import { h, type Child } from '../dom';
import { icon } from '../ui/icons';
import { familyIndex } from '../util/format';
import { isDeceased, isUnborn, moodLevel, moodZh, portrait, relBars, stageZh, whereZh } from '../util/people';
import { PETS, actionsOf, inviteOddsOf, isFamily, isInvite } from '../util/interactions';
import { inviteOddsTone, windowChip } from '../util/v2';
import { feelBadge } from '../ui/personSheet';

const FAMILY = ['clementine', 'mary', 'sarah', 'randolph', 'diana', 'winston_jr', 'marigold'];

function sec(title: string, ico: string, note: string | null, cls: string, ...body: Child[]): HTMLElement {
  return h(
    'section.wpanel',
    { class: cls },
    h('header.wpanel__head', null,
      h('span.wpanel__icon', null, icon(ico)),
      h('h3.wpanel__title', null, title),
      note ? h('span.wpanel__note', null, note) : null),
    h('div.wpanel__body', null, body),
  );
}

function harmony(s: State): HTMLElement {
  const v = familyIndex(s);
  const word = v >= 75 ? '家是暖的。' : v >= 55 ? '家里还亮着灯。' : v >= 35 ? '有人在等你先开口。' : '屋子里很安静。';
  return h('div.harmony', null,
    h('div.harmony__num.t-num', null, String(v)),
    h('div.harmony__side', null,
      h('div.harmony__label', null, '家庭和睦度'),
      h('span.meter.harmony__meter', { class: `meter--${v >= 60 ? 'ok' : v >= 40 ? 'warn' : 'bad'}` },
        h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, v))}%` })),
      h('p.harmony__word.t-kai', null, word)));
}

/** 互动按钮组：后端 person.actions 驱动；不可用时把原因直接写在按钮里。 */
function actionList(p: Person, s: State): HTMLElement {
  const acts = actionsOf(p, s);
  if (!acts.length) return h('p.acts__empty.t-kai', null, '眼下没有可做的事。');
  return h(
    'div.acts',
    null,
    acts.map((a) => {
      const invite = isInvite(a);
      const odds = invite ? inviteOddsOf(a, p) : '';
      const why = a.reason || '现在做不了';
      return h(
        'button.act',
        {
          type: 'button',
          disabled: !a.available,
          class: [a.available ? '' : 'is-off', invite ? 'is-invite' : ''].filter(Boolean).join(' ') || undefined,
          dataset: { act: a.id },
          title: a.available ? (invite ? `${a.hint}（这是邀约：对方可以婉拒）` : a.hint) : why,
          onClick: (ev: Event) => {
            ev.stopPropagation();
            void store.personAction(p.id, a.id);
          },
        },
        h('span.act__label', null, a.label, invite ? h('span.act__kind', null, '邀约') : null),
        h('span.act__meta.t-num', null,
          `${a.hours} 小时${a.cost_cap ? ` · ${a.cost_cap} 资本` : ''}${a.cooldown_left > 0 ? ` · 冷却 ${a.cooldown_left} 天` : ''}`),
        h('span.act__chips', null,
          windowChip(a.window, s.time.phase),
          invite ? h('span.bandchip', { dataset: { tone: inviteOddsTone(odds) }, title: '对方会不会来：只是大致把握，对方可以婉拒' },
            h('span.bandchip__k', null, '来不来'), h('b.bandchip__v', null, odds)) : null),
        h('span.act__hint.t-kai', null, a.available ? (invite ? `${a.hint}（只是邀约：${odds}，对方可以婉拒）` : a.hint) : why),
      );
    }),
  );
}

/** 人物档案的正文：四维关系、情绪、所在地、近期动态、完整生平、互动按钮。 */
function dossier(p: Person, s: State): HTMLElement {
  const gone = isDeceased(p);
  return h(
    'div.dossier',
    null,
    gone ? null : relBars(p),
    h('div.dossier__meta', null,
      feelBadge(p, s),
      gone ? null : h('span.kin__mood', { dataset: { level: moodLevel(p.mood) } }, moodZh(p.mood)),
      h('span.t-kai', null, `所在：${whereZh(p)}`),
      gone ? null : h('span.t-kai', null, `关系：${stageZh(p.stage)}`)),
    gone || !p.recent_note
      ? null
      : h('div.dossier__note', null, h('span.dossier__note-k.t-label', null, '近期动态'), h('p.t-kai', null, p.recent_note)),
    h('p.dossier__bio.t-kai', null, p.bio),
    gone ? h('p.acts__empty.t-kai', null, '已经不在了。') : h('div.dossier__acts', null, h('span.dossier__acts-k.t-label', null, '可以做的事'), actionList(p, s)),
  );
}

function kinCard(p: Person, s: State, open: boolean, toggle: () => void): HTMLElement {
  const gone = isDeceased(p);
  return h(
    'article.kin',
    { dataset: { id: p.id, kind: 'kin', open: String(open), gone: String(gone) } },
    portrait(p, 'kportrait'),
    h(
      'div.kin__main',
      null,
      h(
        'button.kin__head',
        { type: 'button', 'aria-expanded': String(open), onClick: toggle },
        h('span.kin__name', null, p.name),
        h('span.kin__role.t-kai', null, p.role),
        feelBadge(p, s),
        gone ? h('span.stamp', null, '已逝') : h('span.chip.kin__stage', null, stageZh(p.stage)),
        h('span.kin__chev', { 'aria-hidden': 'true' }, icon('arrow')),
      ),
      h('div.kin__body', { hidden: !open }, dossier(p, s)),
    ),
  );
}

function personCard(p: Person, s: State, open: boolean, toggle: () => void): HTMLElement {
  return h(
    'article.person',
    { dataset: { id: p.id, kind: 'person', open: String(open) } },
    h(
      'button.person__head',
      { type: 'button', 'aria-expanded': String(open), onClick: toggle },
      portrait(p, 'pportrait'),
      h('span.person__text', null,
        h('span.person__name', null, p.short || p.name),
        h('span.person__role.t-kai', null, p.role),
        feelBadge(p, s)),
      h('span.person__stage', null, stageZh(p.stage)),
      h('span.person__mood', { dataset: { level: moodLevel(p.mood) } }, moodZh(p.mood)),
    ),
    h('div.person__body', { hidden: !open }, dossier(p, s)),
  );
}

/** 宠物互动按钮：只改自己，不重建整页。 */
function petButton(petId: string, petName: string): HTMLElement {
  const label = `摸摸${petName}`;
  return h('button.btn.btn--sm.btn--paper.pet__btn', {
    type: 'button',
    title: '不花小时，每天一次',
    onClick: (ev: Event) => {
      const btn = ev.currentTarget as HTMLButtonElement;
      btn.disabled = true;
      btn.textContent = '今天陪过它了';
      // 后端没办成（今天已经陪过 / 状态变了）：把按钮放回去，别让人对着一个死按钮发呆
      void store.petInteract(petId).then((ok) => {
        if (ok || !btn.isConnected) return;
        btn.disabled = false;
        btn.textContent = label;
      });
    },
  }, label);
}

export function ChartwellRoom(): Component {
  const colA = h('div.chart__col');
  const colB = h('div.chart__col');
  const el = h('div.chart', null, colA, colB);
  let openKin: string | null = null;
  let openPerson: string | null = null;
  let sig = '';

  /** 局部状态更新：只切换目标卡片的展开类与 body 的显示，不重建整页。 */
  function applyOpen(): void {
    for (const card of el.querySelectorAll<HTMLElement>('.kin, .person')) {
      const id = card.dataset.id ?? '';
      const kind = card.dataset.kind;
      const open = (kind === 'kin' ? openKin : openPerson) === id;
      card.dataset.open = String(open);
      const head = card.querySelector<HTMLElement>('.kin__head, .person__head');
      head?.setAttribute('aria-expanded', String(open));
      const body = card.querySelector<HTMLElement>('.kin__body, .person__body');
      if (body) body.hidden = !open;
    }
  }

  function toggle(kind: 'kin' | 'person', id: string): void {
    if (kind === 'kin') openKin = openKin === id ? null : id;
    else openPerson = openPerson === id ? null : id;
    applyOpen();
  }

  function build(s: State): void {
    const byId = new Map(s.people.map((p) => [p.id, p]));
    // 未出生者（如 1940-06 的小温斯顿）不进入人物列表。
    const kin = FAMILY.map((id) => byId.get(id)).filter((p): p is Person => !!p && !isUnborn(p));
    const others = s.people.filter((p) => p.route && !FAMILY.includes(p.id) && !isFamily(p) && !isUnborn(p));

    colA.textContent = '';
    colA.append(sec('家人', 'chartwell', `${kin.length} 人`, 'wpanel--kin',
      harmony(s),
      h('div.kins', null, kin.map((p) => kinCard(p, s, openKin === p.id, () => toggle('kin', p.id))))));

    colB.textContent = '';
    colB.append(
      sec('人物线', 'diary', `${others.length} 人`, 'wpanel--people',
        others.length
          ? h('div.people', null, others.map((p) => personCard(p, s, openPerson === p.id, () => toggle('person', p.id))))
          : h('p.wpanel__empty.t-kai', null, '还没有别人走进你的生活。')),
      sec('宠物与日常', 'dog', '每天每只一次', 'wpanel--pets',
        h('div.pets', null, PETS.map((pet) =>
          h('div.pet', null,
            h('span.pet__art', { html: pet.art, 'aria-hidden': 'true' }),
            h('div.pet__text', null,
              h('div.pet__top', null, h('span.pet__name', null, pet.name), h('span.pet__kind.t-kai', null, pet.zh)),
              h('p.pet__note.t-kai', null, pet.note),
              petButton(pet.id, pet.name)))))),
    );
  }

  function render(): void {
    const s = store.state;
    if (!s) return;
    const next = [
      s.rev,
      s.time.phase,
      s.hours_left,
      Math.round(s.headline.political_capital),
      s.people.map((p) => `${p.id}:${p.trust}:${p.respect}:${p.intimacy}:${p.resentment}:${p.stage}:${p.mood}:${p.where}:${p.alive}:${p.recent_note ?? ''}:${(p.actions ?? []).map((a) => `${a.id}:${a.available}:${a.cooldown_left}:${a.window ?? ''}:${a.odds ?? ''}`).join(',')}`).join('|'),
    ].join('~');
    if (next === sig) return;
    sig = next;
    const tops = [colA.scrollTop, colB.scrollTop];
    build(s);
    applyOpen();
    colA.scrollTop = tops[0];
    colB.scrollTop = tops[1];
  }

  return { el, update: render };
}