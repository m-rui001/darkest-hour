// 今日待办：每天该点哪些的一行提示。每一项都是"现在可以做的事"，点一下直达。
// 没有可做的事的项显示为已完成（打勾），不占注意力。
import type { State } from '../types';
import type { Component } from '../store';
import { store, memo } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { bulletinOf, deskOf, recentTerritoryChanges } from '../util/v2';

interface AgendaItem {
  id: string;
  icon: string;
  label: string;
  detail: string;
  /** 0 没事可做（已完成）· 1 可以做 · 2 急需处理 */
  level: 0 | 1 | 2;
  count: number;
  /** 右上角红点：有新的重大失守 / 高伤亡战报 */
  dot?: boolean;
  /** 右上角不显示计数（数字已经写在 detail 里，免得连成一串） */
  hideCount?: boolean;
  onClick: () => void;
}

function items(s: State): AgendaItem[] {
  const out: AgendaItem[] = [];
  const go = store.go.bind(store);

  // 怠政：红盒子里有可批的呈文，却连续几天一件公事都没办。排在最前面——不办公事，什么都在往下掉。
  const idle = s.idle_days ?? 0;
  if (idle > 0) {
    out.push({
      id: 'idle',
      icon: 'warning',
      label: '怠政',
      detail: `${idle} 天没办公事 · 资本每天 −${(s.idle_drain ?? 0).toFixed(1)}`,
      level: 2,
      count: idle,
      hideCount: true,
      onClick: () => go(store.ui.room, { redboxOpen: true }),
    });
  }

  // 白厅每日战报：每天早上第一件事——昨天死了多少人、哪里刚丢、哪里正在打
  const bul = bulletinOf(s);
  const falls = recentTerritoryChanges(s).filter((c) => c.fell).length;
  out.push({
    id: 'bulletin',
    icon: 'bulletin',
    label: '战报',
    detail: bul
      ? `昨亡 ${bul.casualties_today} · 激战 ${bul.active_battles.length} 处${falls ? ` · 失守 ${falls}` : ''}`
      : '今天还没有',
    level: store.ui.bulletinAlert ? 2 : 1,
    count: 0,
    dot: store.ui.bulletinAlert,
    onClick: () => store.openBulletin(),
  });

  // 红盒子
  const pending = s.box.filter((b) => b.requires_decision && !b.read).length;
  const unread = s.box.filter((b) => !b.read).length;
  out.push({
    id: 'box',
    icon: 'box',
    label: '红盒子',
    detail: pending ? `${pending} 份等你决定` : unread ? `${unread} 份未读` : '已阅',
    level: pending ? 2 : unread ? 1 : 0,
    count: pending || unread,
    onClick: () => go(store.ui.room, { redboxOpen: true }),
  });

  // 战区：士气或控制吃紧的可下命令战区
  const own = s.war.theaters.filter((t) => !t.foreign);
  const weak = own.filter((t) => t.morale < 0.45 || t.control < 0.45);
  out.push({
    id: 'theater',
    icon: 'map',
    label: '战区训令',
    detail: weak.length ? `${weak.length} 个战区吃紧` : own.length ? `${own.length} 个战区可调` : '无',
    level: weak.length ? 2 : 0,
    count: weak.length,
    onClick: () => go('map', { mapTab: '战区' }),
  });

  const desk = deskOf(s);
  const hoursLeft = s.hours_left ?? 0;
  const canUse = (cooldown: number, actions: typeof desk.speeches): boolean =>
    cooldown <= 0 && actions.some((a) => a.available && hoursLeft >= a.hours && s.headline.political_capital >= a.cost_cap);
  const speechReady = canUse(desk.speech_cd, desk.speeches);
  const inspectReady = canUse(desk.inspect_cd, desk.inspections);
  const pmReady = [speechReady, inspectReady].filter(Boolean).length;
  out.push({
    id: 'pm',
    icon: 'speech',
    label: '首相亲决',
    detail: !s.desk ? '当前战局未开放' : pmReady ? `${pmReady} 项亲决可用` : `演说 ${desk.speech_cd} 天 · 视察 ${desk.inspect_cd} 天`,
    level: pmReady ? 1 : 0,
    count: pmReady,
    onClick: () => go('map', { mapTab: '亲决' }),
  });

  // 生产：库存低于需求的生产线
  const short = s.war.production.filter((p) => p.stock < p.need);
  out.push({
    id: 'prod',
    icon: 'report',
    label: '生产线',
    detail: short.length ? `${short.length} 条短缺` : '库存充足',
    level: short.length ? 1 : 0,
    count: short.length,
    onClick: () => go('map', { mapTab: '生产' }),
  });

  // 科研：空着的研究位
  const free = Math.max(0, s.war.research.slots - s.war.research.active.length);
  out.push({
    id: 'tech',
    icon: 'study',
    label: '科研',
    detail: free ? `${free} 个研究位空着` : '研究位已满',
    level: free ? 1 : 0,
    count: free,
    onClick: () => go('map', { mapTab: '科研' }),
  });

  // 外交：现在就能发起的行动
  const cap = s.headline.political_capital;
  const acts = (s.diplo_actions ?? []).filter((a) => !a.locked && a.cooldown <= 0 && cap >= a.cost);
  out.push({
    id: 'diplo',
    icon: 'telegram',
    label: '外交',
    detail: acts.length ? `${acts.length} 项可发起` : '暂无可做',
    level: acts.length ? 1 : 0,
    count: acts.length,
    onClick: () => go('map', { mapTab: '外交' }),
  });

  // 情报：待判评估（断言可能是假的）
  const asmPending = (s.intel?.assessments ?? []).filter((a) => a.state === 'pending').length;
  out.push({
    id: 'intel',
    icon: 'focus',
    label: '情报',
    detail: asmPending ? `${asmPending} 份等你判断` : '没有待判的',
    level: asmPending ? 2 : 0,
    count: asmPending,
    onClick: () => go('map', { mapTab: '情报' }),
  });

  // 竞选：1945 年 5–7 月
  if (s.campaign?.active) {
    const gap = s.campaign.need - s.campaign.support;
    out.push({
      id: 'campaign',
      icon: 'decision',
      label: '竞选',
      detail: gap > 0 ? `差 ${gap.toFixed(1)} 到胜选线` : '已在胜选线以上',
      level: gap > 0 ? 2 : 1,
      count: s.campaign.days_left,
      onClick: () => go('map', { mapTab: '竞选' }),
    });
  }

  // 国策
  const open = (s.focuses ?? []).filter((f) => f.state === 1).length;
  out.push({
    id: 'focus',
    icon: 'decision',
    label: '国策',
    detail: open ? `${open} 项可选` : '等条件成熟',
    level: open ? 1 : 0,
    count: open,
    onClick: () => go('focus'),
  });

  // 应对（每天一次）
  out.push({
    id: 'coping',
    icon: 'quill',
    label: '应对',
    detail: s.mind.coping_used ? '今天已用过' : '今天还没用',
    level: s.mind.coping_used ? 0 : 1,
    count: s.mind.coping_used ? 0 : 1,
    onClick: () => go('study'),
  });

  // 医生：出现先兆
  const signs = s.mind.warning_signs.length;
  out.push({
    id: 'doctor',
    icon: 'bell',
    label: '医生',
    detail: signs ? `${signs} 项先兆` : '没有先兆',
    level: signs ? 2 : 0,
    count: signs,
    onClick: () => go('study'),
  });

  // 日记：今天有没有记
  const today = s.diary.some((e) => e.date === s.time.date);
  out.push({
    id: 'diary',
    icon: 'diary',
    label: '日记',
    detail: today ? '今天已记' : '今天还没记',
    level: today ? 0 : 1,
    count: today ? 0 : 1,
    onClick: () => go('diary'),
  });

  return out;
}

export function AgendaBar(): Component {
  const list = h('div.agenda__list', { role: 'list', 'aria-label': '今日待办' });
  const el = h('div.agenda', null, h('span.agenda__title', null, '今日待办'), list);

  return {
    el,
    update() {
      const s = store.state;
      if (!s) return;
      const list2 = items(s);
      const todo = list2.filter((i) => i.level > 0).length;
      // 签名取“看得见的东西”而不是 s.rev：一次 tick 之后十个待办项里往往一个都没变，
      // 原来却要把 15 个按钮连同内联 SVG 图标整排重建。
      const sig = `${list2.map((i) => `${i.id}:${i.level}:${i.count}:${i.detail}:${i.dot ? 1 : 0}`).join('|')}|${store.ui.room}|${store.ui.redboxOpen}|${store.ui.mapTab}|${store.ui.bulletinAlert}`;
      memo(list, sig, () =>
        list2.map((it) =>
          h(
            'button.agenda__item',
            {
              type: 'button',
              role: 'listitem',
              class: `is-l${it.level}`,
              title: `${it.label}：${it.detail}`,
              onClick: it.onClick,
            },
            h('span.agenda__icon', null, icon(it.icon)),
            h('span.agenda__text', null, h('span.agenda__label', null, it.label), h('span.agenda__detail', null, it.detail)),
            it.level === 0
              ? h('span.agenda__done', { 'aria-label': '已完成' }, '✓')
              : it.dot
                ? h('span.agenda__dot', { 'aria-label': '有新的重大战报', title: '今天早上有重大失守或高伤亡' })
                : it.hideCount
                  ? null
                  : h('span.agenda__count.t-num', null, String(it.count)),
          ),
        ),
      );
      el.dataset.todo = String(todo);
    },
  };
}
