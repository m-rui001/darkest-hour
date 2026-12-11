// 极简 DOM 助手：无框架，够用即可。
// h('div.cls#id', { props }, ...children) —— 标签名支持 "tag.class1.class2#id" 简写。

export type Child = Node | string | number | null | undefined | false | Child[];

export interface Props {
  /** 事件：onClick / onInput / onKeydown … */
  [key: string]: unknown;
}

const SVG_NS = 'http://www.w3.org/2000/svg';

export function append(parent: Node, child: Child): void {
  if (child === null || child === undefined || child === false) return;
  if (Array.isArray(child)) {
    for (const c of child) append(parent, c);
    return;
  }
  if (child instanceof Node) parent.appendChild(child);
  else parent.appendChild(document.createTextNode(String(child)));
}

export function h<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  props?: Props | null,
  ...children: Child[]
): HTMLElementTagNameMap[K];
export function h(tag: string, props?: Props | null, ...children: Child[]): HTMLElement;
export function h(tag: string, props?: Props | null, ...children: Child[]): HTMLElement {
  const [name, ...rest] = tag.split(/(?=[.#])/);
  const el = document.createElement(name || 'div');
  for (const token of rest) {
    if (token[0] === '.') el.classList.add(token.slice(1));
    else if (token[0] === '#') el.id = token.slice(1);
  }
  if (props) {
    for (const [key, value] of Object.entries(props)) {
      if (value === null || value === undefined || value === false) continue;
      if (key === 'class' || key === 'className') {
        for (const c of String(value).split(/\s+/).filter(Boolean)) el.classList.add(c);
      } else if (key === 'style') {
        if (typeof value === 'string') el.setAttribute('style', value);
        else Object.assign(el.style, value as Partial<CSSStyleDeclaration>);
      } else if (key === 'dataset') {
        Object.assign(el.dataset, value as Record<string, string>);
      } else if (key === 'html') {
        el.innerHTML = String(value);
      } else if (key.startsWith('on') && typeof value === 'function') {
        el.addEventListener(key.slice(2).toLowerCase(), value as EventListener);
      } else if (key === 'ref' && typeof value === 'function') {
        (value as (el: HTMLElement) => void)(el);
      } else if (value === true) {
        el.setAttribute(key, '');
      } else {
        el.setAttribute(key, String(value));
      }
    }
  }
  append(el, children);
  return el;
}

/** 由 SVG 源码字符串创建节点（图标全部为内联手绘 SVG）。 */
export function svg(markup: string, className?: string): SVGElement {
  const tpl = document.createElement('template');
  tpl.innerHTML = markup.trim();
  const node = tpl.content.firstElementChild;
  if (!node || !(node instanceof SVGElement)) {
    const fallback = document.createElementNS(SVG_NS, 'svg');
    if (className) fallback.setAttribute('class', className);
    return fallback;
  }
  if (className) node.setAttribute('class', className);
  return node;
}

/** 清空并重新填充。 */
export function fill(el: Element, ...children: Child[]): void {
  el.textContent = '';
  append(el, children);
}

export function clear(el: Element): void {
  el.textContent = '';
}

/** 切换类名并返回当前是否含有。 */
export function toggle(el: Element, cls: string, force?: boolean): boolean {
  return el.classList.toggle(cls, force);
}

export function setText(el: Element, text: string): void {
  if (el.textContent !== text) el.textContent = text;
}
