// 场景背景：/assets/backgrounds/<cg>.jpg + 缓慢推镜。
// 图片缺失（或加载失败）时，下面的 CSS 兜底始终在画：战时色调渐变 + 窗光 + 灯晕 + 烟尘 + 颗粒。
// 兜底是"设计过的"，不是灰块：按 cg 名猜测场景类型，选不同色板与构图。
import { h } from '../dom';

export type BackdropKind = 'interior' | 'city' | 'sea' | 'country' | 'hall';

const RULES: [RegExp, BackdropKind][] = [
  [/boardroom|room|office|study|no10|downing|cabinet|library|bedroom|garden_room/, 'interior'],
  [/street|london|blitz|raid|city|sky|roof|station|factory/, 'city'],
  [/sea|ocean|ship|navy|convoy|harbou?r|dock|atlantic|channel/, 'sea'],
  [/chartwell|garden|home|house|pond|wall|terrace|field/, 'country'],
  [/palace|buckingham|commons|parliament|chamber|hall|abbey|whitehall/, 'hall'],
];

export function kindOf(cg: string): BackdropKind {
  for (const [re, kind] of RULES) if (re.test(cg)) return kind;
  return 'interior';
}

export interface Backdrop {
  el: HTMLElement;
  setCg(cg: string): void;
}

export function Backdrop(cg: string): Backdrop {
  const img = h('img', { class: 'bd__img', alt: '', decoding: 'async' });
  const el = h(
    'div.bd',
    { dataset: { kind: kindOf(cg) } },
    // 推镜层：兜底与位图一起缓慢推近
    h(
      'div.bd__pan',
      null,
      // ---- CSS 兜底（永远存在，图片加载成功后被盖住） ----
      h('div.bd__base'),
      h('div.bd__windows', null, h('i'), h('i'), h('i')),
      h('div.bd__lamp'),
      h('div.bd__beam'),
      h('div.bd__table'),
      h('div.bd__smoke.bd__smoke--a'),
      h('div.bd__smoke.bd__smoke--b'),
      // ---- 位图 ----
      img,
    ),
    // ---- 统一后期 ----
    h('div.bd__shade'),
    h('div.bd__grain'),
    h('div.bd__vig'),
  );

  img.addEventListener('load', () => {
    el.classList.add('has-img');
    el.classList.remove('is-nobg');
  });
  img.addEventListener('error', () => {
    el.classList.remove('has-img');
    el.classList.add('is-nobg');   // 供场景层显示"示意背景"角标
    img.removeAttribute('src');
  });

  function setCg(next: string): void {
    el.dataset.kind = kindOf(next);
    el.classList.remove('has-img');
    el.classList.remove('is-nobg');
    // 插画（CG）放在 /assets/illust/，用 ../illust/ 前缀区分
    if (next) {
      const url = next.startsWith('../') ? `/assets/${next.slice(3)}.jpg` : `/assets/backgrounds/${encodeURIComponent(next)}.jpg`;
      img.src = url;
    }
  }

  if (cg) setCg(cg);
  return { el, setCg };
}
