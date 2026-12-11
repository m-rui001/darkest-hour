// 场景层内的弹窗：日记 / 存档 / 设置。键盘打开弹窗时，场景层快捷键让位。
import type { SaveSlot } from '../types';
import { store } from '../store';
import { audio } from '../audio/engine';
import * as api from '../api';
import { h } from '../dom';
import { icon } from '../ui/icons';
import { PHASE_ZH } from '../util/format';
import { diaryModalBody } from '../rooms/DiaryRoom';
import { backlogList } from './backlog';
import { getPace, setPace, type Pace } from '../shell/uiPrefs';
import { applyScale, currentScale, toggleFocusMode, toggleFullscreen } from '../shell/uiPrefs';

/** 存档卡上的心境文字（与书房同一套说法）。 */
const EP_ZH: Record<string, string> = {
  euthymia: '正常', prodrome_mania: '躁狂前驱', prodrome_depression: '抑郁前驱',
  hypomania: '轻躁狂', mania: '躁狂', depression: '抑郁', mixed: '混合', recovery: '恢复', psychotic: '精神病性',
};

/** 存 / 读档弹窗打开时，全局 F5 / F9 写完要刷新卡片网格。 */
let refreshSaveModal: () => void = () => {};

interface ModalHandle {
  el: HTMLElement;
  close(): void;
}

const stack: ModalHandle[] = [];

/** 外壳（场景层之外）也能打开弹窗：注册后由按钮调用。 */
export const modalActions = { openDiary: (): void => {}, openSave: (): void => {}, openSettings: (): void => {}, openHelp: (): void => {}, openCredits: (): void => {}, openBacklog: (): void => {}, openGallery: (): void => {} };

// Esc 关闭最上层弹窗（全局，不依赖场景层是否在显示）
if (typeof window !== 'undefined') {
  window.addEventListener('keydown', (ev: KeyboardEvent) => {
    if (ev.key === 'Escape' && stack.length) {
      closeTopModal();
      ev.stopPropagation();
    }
  });

  // F5 快速存档 / F9 快速读档：全局生效（浏览器默认的 F5 刷新要拦掉）
  window.addEventListener('keydown', (ev: KeyboardEvent) => {
    if (ev.key !== 'F5' && ev.key !== 'F9') return;
    if (ev.ctrlKey || ev.altKey || ev.metaKey) return;
    const s = store.state;
    if (!s || store.ui.title) return;
    const t = ev.target as HTMLElement | null;
    if (t && (t.tagName === 'INPUT' || t.tagName === 'TEXTAREA' || t.isContentEditable)) return;
    ev.preventDefault();
    if (ev.key === 'F5') {
      void store.save('quick').then(() => refreshSaveModal());
      return;
    }
    if (s.scene) { store.pushToast('场景进行中：读完再读档', 'error'); return; }
    void store.load('quick').then((ok) => {
      if (!ok) return;
      store.setUI({ title: false });
      closeTopModal();
    });
  });
}

export function isModalOpen(): boolean {
  return stack.length > 0;
}

export function closeTopModal(): boolean {
  const top = stack[stack.length - 1];
  if (!top) return false;
  top.close();
  return true;
}

function modal(title: string, en: string, body: Node | Node[], host: HTMLElement, wide = false): ModalHandle {
  const panel = h(
    'div.modal__panel.paper',
    { role: 'dialog', 'aria-modal': 'true', 'aria-label': title },
    h(
      'header.modal__head',
      null,
      h('div.modal__titles', null, h('h2.modal__title.t-display', null, title), h('span.modal__en.t-type', null, en)),
      h('button.modal__x', { type: 'button', 'aria-label': '关闭', onClick: () => handle.close() }, icon('close')),
    ),
    h('div.modal__body', null, body),
  );
  const el = h('div.modal', { class: wide ? 'is-wide' : '', onClick: (ev: Event) => { if (ev.target === el) handle.close(); } }, panel);
  const handle: ModalHandle = {
    el,
    close() {
      const i = stack.indexOf(handle);
      if (i >= 0) stack.splice(i, 1);
      el.classList.add('is-leaving');
      window.setTimeout(() => el.remove(), 180);
    },
  };
  stack.push(handle);
  host.appendChild(el);
  return handle;
}

function backlogBody(): HTMLElement {
  const list = backlogList();
  const box = h('div.backlog');
  if (!list.length) {
    box.append(h('p.modal__empty.t-kai', null, '还没有读过什么。'));
    return box;
  }
  for (const e of list) {
    if (e.kind === 'scene') box.append(h('div.backlog__scene.t-type', null, e.text));
    else if (e.kind === 'choice') box.append(h('div.backlog__choice', null, h('span.backlog__k', null, '你选了'), h('span', null, e.text)));
    else box.append(h('div.backlog__line', null, h('span.backlog__who', null, e.who ?? ''), h('span.backlog__text.t-kai', null, e.text)));
  }
  window.setTimeout(() => { box.scrollTop = box.scrollHeight; }, 0);
  return box;
}

function saveBody(): HTMLElement {
  const grid = h('div.slots');
  const labelIn = h('input.save__in', { type: 'text', maxlength: '40', placeholder: '存档名（可不填）', 'aria-label': '存档名' }) as HTMLInputElement;
  const noteIn = h('input.save__in', { type: 'text', maxlength: '80', placeholder: '备注（可不填）', 'aria-label': '存档备注' }) as HTMLInputElement;
  const quickSave = h('button.btn.btn--red', { type: 'button', title: '写入「快速」槽位（F5）' }, '快速存档 F5');
  const quickLoad = h('button.btn', { type: 'button', title: '读取「快速」槽位（F9）' }, '快速读档 F9');
  const status = h('span.save__status');
  const bar = h(
    'div.save__bar',
    null,
    h('label.save__field', null, h('span.save__fk', null, '存档名'), labelIn),
    h('label.save__field', null, h('span.save__fk', null, '备注'), noteIn),
    h('div.save__quick', null, quickSave, quickLoad),
  );
  const hint = h('p.save__hint', null, 'F5 快速存档 · F9 快速读档 · 自动存档每天写一次。点卡片上的「存入」会把上面的存档名与备注一起写进去。');
  const wrap = h('div.save', null, bar, hint, status, grid);

  let slots: SaveSlot[] = [];
  const ui: { confirm: { slot: string; kind: 'save' | 'delete' } | null; rename: string | null } = { confirm: null, rename: null };
  const opts = (): api.SaveOpts => ({ label: labelIn.value.trim() || undefined, note: noteIn.value.trim() || undefined });
  const slotName = (s: SaveSlot): string =>
    s.label && s.label.trim()
      ? s.label
      : s.slot === 'auto' ? '自动存档' : s.slot === 'quick' ? '快速存档' : `存档位 ${s.slot}`;

  async function refresh(): Promise<void> {
    slots = await api.listSlots();
    draw();
  }

  function draw(): void {
    grid.textContent = '';
    for (const s of slots) grid.append(card(s));
    status.textContent = '';
  }

  function card(s: SaveSlot): HTMLElement {
    const isAuto = s.slot === 'auto';
    const isQuick = s.slot === 'quick';
    const no = isAuto ? '自动' : isQuick ? '快速' : s.slot;
    const facts: [string, string][] = s.empty ? [] : [
      ['日期', `${s.date ?? '—'} · ${PHASE_ZH[s.phase ?? 'morning']}${s.day_num ? ` · 第 ${s.day_num} 天` : ''}`],
      ['国家意志', s.headline !== undefined ? String(Math.round(s.headline)) : '—'],
      ['战局努力度', s.effort !== undefined ? `${Math.round(s.effort * 100)}%` : '—'],
      ['心境', s.episode ? EP_ZH[s.episode] ?? s.episode : '—'],
      ['待决红盒', s.pending_box !== undefined ? `${s.pending_box} 份` : '—'],
      ['政治资本', s.political_capital !== undefined ? String(Math.round(s.political_capital)) : '—'],
    ];

    let foot: HTMLElement;
    if (ui.rename === s.slot && !s.empty) {
      const l = h('input.save__in', { type: 'text', maxlength: '40', value: s.label ?? '', 'aria-label': '存档名' }) as HTMLInputElement;
      const n = h('input.save__in', { type: 'text', maxlength: '80', value: s.note ?? '', 'aria-label': '存档备注' }) as HTMLInputElement;
      foot = h('div.slot__edit', null,
        l, n,
        h('div.slot__editops', null,
          h('button.btn.btn--sm.btn--paper', { type: 'button', onClick: () => { ui.rename = null; void store.renameSave(s.slot, l.value.trim(), n.value.trim()).then(refresh); } }, '保存'),
          h('button.btn.btn--sm', { type: 'button', onClick: () => { ui.rename = null; draw(); } }, '取消')));
    } else if (ui.confirm && ui.confirm.slot === s.slot) {
      const del = ui.confirm.kind === 'delete';
      foot = h('div.slot__confirm', null,
        h('span.slot__warn', null, del ? `删除《${slotName(s)}》？删掉就找不回来了。` : `《${slotName(s)}》已有存档，确定覆盖？`),
        h('div.slot__confirmops', null,
          h('button.btn.btn--sm.btn--red', { type: 'button', onClick: () => {
            ui.confirm = null;
            if (del) void store.deleteSave(s.slot).then(refresh);
            else void store.save(s.slot, opts()).then(refresh);
          } }, del ? '确认删除' : '确认覆盖'),
          h('button.btn.btn--sm', { type: 'button', onClick: () => { ui.confirm = null; draw(); } }, '取消')));
    } else {
      foot = h('div.slot__actions', null,
        h('button.btn.btn--sm.btn--paper', {
          type: 'button',
          disabled: isAuto,
          title: isAuto ? '自动存档每天写一次，不能手动存' : s.empty ? '写入这个槽位' : '覆盖这个槽位',
          onClick: () => {
            if (s.empty) void store.save(s.slot, opts()).then(refresh);
            else { ui.confirm = { slot: s.slot, kind: 'save' }; draw(); }
          },
        }, s.empty ? '存入' : '覆盖'),
        h('button.btn.btn--sm', {
          type: 'button',
          disabled: s.empty,
          onClick: () => void doLoad(s.slot),
        }, '读取'),
        h('button.btn.btn--sm', { type: 'button', disabled: s.empty, onClick: () => { ui.rename = s.slot; draw(); } }, '改名'),
        h('button.btn.btn--sm', {
          type: 'button',
          disabled: s.empty,
          onClick: () => { ui.confirm = { slot: s.slot, kind: 'delete' }; draw(); },
        }, '删除'));
    }

    return h(
      'li.slot',
      { class: `${s.empty ? 'is-empty' : ''} ${isAuto ? 'is-auto' : ''} ${isQuick ? 'is-quick' : ''}`, dataset: { slot: s.slot } },
      h('div.slot__top', null,
        h('span.slot__no', null, no),
        h('div.slot__head', null,
          h('span.slot__name', null, slotName(s)),
          h('span.slot__stamp.t-type', null, s.empty ? '空槽位' : (s.saved_at || '—')))),
      s.empty
        ? h('p.slot__blank.t-kai', null, isAuto ? '每天第一次推进时自动写入。' : '还没有存过。')
        : h('div.slot__facts', null, facts.map(([k, v], i) => h('div.slot__fact', { class: i === 0 ? 'is-wide' : '' }, h('span.slot__fk', null, k), h('span.slot__fv.t-num', null, v)))),
      s.empty ? null : h('p.slot__note.t-kai', null, s.note && s.note.trim() ? s.note : '（没有备注）'),
      foot,
    );
  }

  async function doLoad(slot: string): Promise<void> {
    const ok = await store.load(slot);
    if (ok) { store.setUI({ title: false }); closeTopModal(); }
  }

  quickSave.addEventListener('click', () => void store.save('quick', opts()).then(refresh));
  quickLoad.addEventListener('click', () => void doLoad('quick'));

  void refresh();
  refreshSaveModal = () => void refresh();
  return wrap;
}
function settingsBody(): HTMLElement {
  const s = store.state;
  const audioRow = (() => {
    const on = !audio.isMuted();
    const btn = h('button.toggle', { type: 'button', class: on ? 'is-on' : '', 'aria-pressed': String(on) }, h('span.toggle__knob'));
    btn.addEventListener('click', () => {
      const next = !btn.classList.contains('is-on');
      btn.classList.toggle('is-on', next);
      btn.setAttribute('aria-pressed', String(next));
      audio.setMuted(!next);
    });
    return h('li.settings__row', null,
      h('div.settings__text', null, h('span.settings__zh', null, '声音'), h('span.settings__hint.t-kai', null, '音效与氛围垫音')),
      btn);
  })();
  const musicRow = (() => {
    const range = h('input.settings__range', {
      type: 'range', min: '0', max: '100', step: '5', value: String(Math.round(audio.musicVolume() * 100)),
      'aria-label': '配乐音量',
    }) as HTMLInputElement;
    range.addEventListener('input', () => audio.setMusicVolume(Number(range.value) / 100));
    return h('li.settings__row', null,
      h('div.settings__text', null, h('span.settings__zh', null, '配乐音量'), h('span.settings__hint.t-kai', null, '场景与房间的配乐')),
      range);
  })();
  const paceRow = (() => {
    const cur = getPace();
    const opts: [Pace, string][] = [['slow', '慢'], ['mid', '中'], ['fast', '快']];
    const seg = h('div.speed__seg', { role: 'group', 'aria-label': '文字速度' },
      opts.map(([v, label]) => h('button.speed__btn', {
        type: 'button', class: v === cur ? 'is-on' : '', 'aria-pressed': String(v === cur),
        onClick: (ev: Event) => {
          setPace(v);
          for (const b of Array.from(seg.children)) { b.classList.toggle('is-on', b === ev.currentTarget); b.setAttribute('aria-pressed', String(b === ev.currentTarget)); }
        },
      }, label)));
    return h('li.settings__row', null,
      h('div.settings__text', null, h('span.settings__zh', null, '文字速度'), h('span.settings__hint.t-kai', null, '打字与自动播放的快慢')),
      seg);
  })();
  const uiRow = h('li.settings__row', null,
    h('div.settings__text', null, h('span.settings__zh', null, '界面'), h('span.settings__hint.t-kai', null, '专注（Z）· 全屏（F / F11）· 缩放')),
    h('div.settings__acts', null,
      h('button.btn.btn--paper.btn--sm', { type: 'button', onClick: () => toggleFocusMode() }, '专注'),
      h('button.btn.btn--paper.btn--sm', { type: 'button', onClick: () => applyScale(currentScale() - 1.5) }, 'A−'),
      h('button.btn.btn--paper.btn--sm', { type: 'button', onClick: () => applyScale(currentScale() + 1.5) }, 'A＋'),
      h('button.btn.btn--paper.btn--sm', { type: 'button', onClick: () => toggleFullscreen() }, '全屏')));
  const rows: { key: 'safe_mode' | 'auto_daily' | 'reduce_motion'; zh: string; hint: string }[] = [
    { key: 'safe_mode', zh: '安全模式', hint: '隐藏成瘾性用药与自伤描写' },
    { key: 'auto_daily', zh: '自动日常', hint: 'C 级日常自动播放' },
    { key: 'reduce_motion', zh: '减少动效', hint: '关闭抖动与粒子' },
  ];
  const creditsBtn = h('button.btn.btn--paper.btn--sm', { type: 'button' }, '查看');
  creditsBtn.addEventListener('click', () => openCreditsModal());
  const creditsRow = h('li.settings__row', null,
    h('div.settings__text', null, h('span.settings__zh', null, '素材来源与授权'), h('span.settings__hint.t-kai', null, '照片、背景与配乐')),
    creditsBtn);
  const galleryBtn = h('button.btn.btn--paper.btn--sm', { type: 'button', onClick: () => modalActions.openGallery() }, '打开');
  const galleryRow = h('li.settings__row', null,
    h('div.settings__text', null, h('span.settings__zh', null, '插画收藏'), h('span.settings__hint.t-kai', null, '已经看过的关键场景')),
    galleryBtn);
  return h(
    'ul.settings',
    null,
    [audioRow, musicRow, paceRow, uiRow, galleryRow, creditsRow, ...rows.map((r) => {
      const on = !!s?.game[r.key];
      const btn = h('button.toggle', { type: 'button', class: on ? 'is-on' : '', 'aria-pressed': String(on) }, h('span.toggle__knob'));
      btn.addEventListener('click', () => {
        const next = !btn.classList.contains('is-on');
        btn.classList.toggle('is-on', next);
        btn.setAttribute('aria-pressed', String(next));
        // 后端没改成（开关被锁 / 存档不兼容）：把开关拨回去，别让界面骗人
        void store.send({ cmd: 'set_config', key: r.key, value: next }).then((ok) => {
          if (ok || !btn.isConnected) return;
          btn.classList.toggle('is-on', !next);
          btn.setAttribute('aria-pressed', String(!next));
        });
      });
      return h(
        'li.settings__row',
        null,
        h('div.settings__text', null, h('span.settings__zh', null, r.zh), h('span.settings__hint.t-kai', null, r.hint)),
        btn,
      );
    })],
  );
}

interface CreditsSection {
  title: string;
  rows: string[][];
}

function creditsBody(): HTMLElement {
  const box = h('div.credits', null, h('p.t-kai', null, '正在读取……'));
  void fetch('/api/credits')
    .then((r) => r.json())
    .then((d: Record<string, CreditsSection>) => {
      box.replaceChildren();
      const pick = (head: string[], names: string[]): number => head.findIndex((x) => names.some((n) => x.toLowerCase().includes(n)));
      for (const key of ['photos', 'portraits', 'illust', 'backgrounds', 'music', 'map', 'fonts']) {
        const sec = d[key];
        if (!sec || !sec.rows || sec.rows.length < 1) continue;
        const hasHead = sec.rows.length > 1 && sec.rows[0].some((x) => /license|授权/i.test(x));
        const head = hasHead ? sec.rows[0] : [];
        const iName = hasHead ? pick(head, ['title', 'name', 'file']) : 0;
        const iAuthor = hasHead ? pick(head, ['artist', 'author', 'composer', 'performer']) : 3;
        const iLic = hasHead ? pick(head, ['license']) : 4;
        const iSrc = hasHead ? pick(head, ['source', 'page', 'url']) : 2;
        box.append(
          h('h3.credits__h', null, sec.title),
          h(
            'table.credits__table',
            null,
            h(
              'tbody',
              null,
              (hasHead ? sec.rows.slice(1) : sec.rows).map((r) =>
                h(
                  'tr',
                  null,
                  h('td', null, (iName >= 0 ? r[iName] : '') ?? ''),
                  h('td', null, (iAuthor >= 0 ? r[iAuthor] : '') ?? ''),
                  h('td', null, (iLic >= 0 ? r[iLic] : '') ?? ''),
                  h('td', null, iSrc >= 0 && r[iSrc] ? h('a', { href: r[iSrc], target: '_blank', rel: 'noreferrer' }, '来源') : ''),
                ),
              ),
            ),
          ),
        );
      }
      if (!box.childElementCount) box.append(h('p.t-kai', null, '尚未登记素材授权。'));
    })
    .catch(() => box.replaceChildren(h('p.t-kai', null, '读取失败。')));
  return box;
}

interface GalleryItem { id: string; title: string }

/** CG 收藏：全部插画，未解锁的只显示一把锁。 */
function galleryBody(host: HTMLElement): HTMLElement {
  const box = h('div.gallery', null, h('p.gallery__count.t-kai', null, '正在读取……'));
  void fetch('/api/gallery')
    .then((r) => r.json())
    .then((d: { all?: GalleryItem[]; seen?: string[] }) => {
      // 按标题里的日期排序（序幕 1921 → 1945），没有日期的（日常场景）排最后
      const items = [...(d.all ?? [])].sort((a, b) => {
        const ka = /^\d{4}-\d{2}-\d{2}/.test(a.title) ? a.title.slice(0, 10) : '9999-99-99';
        const kb = /^\d{4}-\d{2}-\d{2}/.test(b.title) ? b.title.slice(0, 10) : '9999-99-99';
        return ka === kb ? a.id.localeCompare(b.id) : ka < kb ? -1 : 1;
      });
      const seen = new Set(d.seen ?? []);
      const got = items.filter((i) => seen.has(i.id)).length;
      box.replaceChildren(h('p.gallery__count.t-kai', null, `已解锁 ${got} / ${items.length}`));
      const grid = h('div.gallery__grid');
      for (const it of items) {
        const ok = seen.has(it.id);
        const cell = h(
          'button.gallery__cell',
          { type: 'button', class: ok ? '' : 'is-locked', title: ok ? it.title : '尚未看到这一幕', disabled: !ok },
          ok ? h('img.gallery__img', { src: `/assets/illust/${encodeURIComponent(it.id)}.jpg`, alt: it.title, loading: 'lazy' }) : h('span.gallery__lock', null, icon('lock')),
          ok ? h('span.gallery__cap.t-kai', null, it.title) : null,
        );
        if (ok) cell.addEventListener('click', () => modal(it.title, 'CG', h('img.gallery__full', { src: `/assets/illust/${encodeURIComponent(it.id)}.jpg`, alt: it.title }), host, true));
        grid.append(cell);
      }
      box.append(grid);
      if (!items.length) box.append(h('p.t-kai', null, '还没有登记插画。'));
    })
    .catch(() => box.replaceChildren(h('p.t-kai', null, '读取失败。')));
  return box;
}

const HELP: [string, string][] = [
  ['一天四段', '晨、昼、暮、夜。点右上角"推进"过一段。'],
  ['时间', '每个阶段只有几个小时能办公（书房里排作息）。批文件、下训令、核实情报、竞选都要花时间。'],
  ['场景', '有场景时时间停下。空格或回车翻页，读完选一个；数字键 1–9 直接选；A 自动播放；H 纯享画面。'],
  ['红盒子', '待阅件与待决件。默认收起成右侧窄条，点它展开。呈文有期限，逾期不批会有后果；待决件满 8 份，新呈文停递。'],
  ['提案制', '你不能直接下令生产多少、也不能定科研课题。生产线与科研以呈文形式递上来，你只能批、驳、缓、加码、压过去。'],
  ['地图室', '战区训令、生产线、科研、海空、外交、情报。面板在地图左侧，点开才展开。'],
  ['情报', '评估可能是假的，互相矛盾的评估是常态。核实要花时间与资本；采信错了会吃亏，是真的却没采信也会。'],
  ['战局努力度', '补给、制空、准备度、装备库存的综合。低于三成前线会被推回，连续 120 天战败；也决定胜仗来得早还是晚。'],
  ['国策', '每选一个国策就是选一条分支。互斥的国策只能选一个，选了就不能回头。'],
  ['书房', '情绪曲线、日程环、医生与用药、应对（每天一次）。睡眠债会拖垮你。'],
  ['内阁', '七条支柱决定你还能走多远。点阁员看四维关系。'],
  ['1945 竞选', '你也是候选人。执政记录决定基本盘，胜选线 62；去竞选要花时间与资本，自大越高越容易在话筒前说错话。'],
  ['快捷键', 'F / F11 全屏（独立窗口里 F11 才是真全屏，会盖住任务栏），Z 专注模式（只留房间），L 对话回顾，D 日记，S 存档，O 设置；地图室抽屉用 Esc 收起。'],
];

function helpBody(): HTMLElement {
  return h('dl.help', null, HELP.map(([k, v]) => h('div.help__row', null, h('dt.help__k', null, k), h('dd.help__v.t-kai', null, v))));
}

export interface SceneModals {
  openBacklog(): void;
  openDiary(): void;
  openSave(): void;
  openSettings(): void;
  openCredits(): void;
  openHelp(): void;
  openGallery(): void;
}

let openCreditsModal: () => void = () => {};

export function SceneModals(host: HTMLElement): SceneModals {
  // 设置里的"素材来源"按钮直接调这个：原先只在 openCredits() 里才赋值，按钮拿到的永远是空函数
  openCreditsModal = () => modal('素材来源与授权', 'CREDITS', creditsBody(), host, true);
  const m: SceneModals = {
    openBacklog() {
      modal('对话回顾', 'BACKLOG', backlogBody(), host, true);
    },
    openDiary() {
      modal('柯尔维尔日记', 'DIARY', diaryModalBody(), host, true);
    },
    openSave() {
      modal('存档', 'SAVE / LOAD', saveBody(), host, true);
    },
    openSettings() {
      modal('设置', 'SETTINGS', settingsBody(), host);
    },
    openCredits() {
      openCreditsModal();
    },
    openHelp() {
      modal('怎么玩', 'HOW TO PLAY', helpBody(), host, true);
    },
    openGallery() {
      modal('插画收藏', 'GALLERY', galleryBody(host), host, true);
    },
  };
  modalActions.openHelp = m.openHelp;
  modalActions.openBacklog = m.openBacklog;
  modalActions.openCredits = m.openCredits;
  modalActions.openDiary = m.openDiary;
  modalActions.openSave = m.openSave;
  modalActions.openSettings = m.openSettings;
  modalActions.openGallery = m.openGallery;
  return m;
}

/** 供非场景层（例如外壳调试）使用的空实现。 */
export const noModals: SceneModals = { openBacklog() {}, openDiary() {}, openSave() {}, openSettings() {}, openCredits() {}, openHelp() {}, openGallery() {} };