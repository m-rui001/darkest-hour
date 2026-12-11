// 人物相关的共享小工具：肖像、心情、关系阶段、地点。
import type { Person } from '../types';
import { h } from '../dom';

export const STAGE_ZH = ['未识', '陌生', '熟悉', '信任', '亲密', '托付'];

export function stageZh(stage: number): string {
  return STAGE_ZH[Math.max(0, Math.min(STAGE_ZH.length - 1, Math.round(stage)))] ?? '未识';
}

const MOOD_ZH: Record<string, string> = {
  calm: '平静', bright: '愉快', restless: '躁动', low: '低落', steady: '沉稳', tired: '疲惫',
  blunt: '生硬', sharp: '尖刻', dry: '冷淡', aloof: '疏离', proud: '傲然', confident: '自信',
  defiant: '挑衅', bitter: '怨怼', austere: '严峻', ambitious: '野心', somber: '阴郁',
  watchful: '警觉', warm: '温和', gone: '已逝',
  cold: '冷峻', charming: '迷人', defensive: '戒备', wary: '警惕', frail: '衰弱',
  quiet: '沉静', prickly: '易怒', stubborn: '倔强',
};

export function moodZh(mood: string): string {
  return MOOD_ZH[mood] ?? mood;
}

/** 心情 → 语义色等级（用于小圆点）。 */
export function moodLevel(mood: string): 'ok' | 'warn' | 'bad' | 'mute' {
  switch (mood) {
    case 'bright':
    case 'warm':
    case 'confident':
    case 'calm':
    case 'steady':
      return 'ok';
    case 'restless':
    case 'sharp':
    case 'ambitious':
    case 'defiant':
    case 'watchful':
    case 'proud':
      return 'warn';
    case 'low':
    case 'bitter':
    case 'somber':
    case 'tired':
    case 'austere':
      return 'bad';
    default:
      return 'mute';
  }
}

const WHERE_ZH: Record<string, string> = {
  no10: '唐宁街十号', admiralty: '海军部', chartwell: '查特韦尔', chequers: '契克斯',
  commons: '下院', buckingham: '白金汉宫', storeys_gate: '斯托里门首相办公厅',
  bletchley: '布莱切利园', washington: '华盛顿', london: '伦敦', gone: '——',
  cairo: '开罗', stanmore: '斯坦莫尔', uxbridge: '阿克斯布里奇', gibraltar: '直布罗陀',
  alexandria: '亚历山大港', berlin: '柏林', rome: '罗马', dublin: '都柏林', moscow: '莫斯科',
  libya: '利比亚', singapore: '新加坡', malaya: '马来亚', burma: '缅甸', stalingrad: '斯大林格勒',
  algiers: '阿尔及尔', pearl_harbor: '珍珠港', pacific: '太平洋', tokyo: '东京', india: '印度',
  italy: '意大利', canberra: '堪培拉', chungking: '重庆', australia: '澳大利亚',
};

/**
 * 后端新增的生命周期 / 外事 / 关系标签字段（types.ts 的 Person 未含这些可选字段，这里做本地扩展，
 * 避免改动共享类型文件）。
 */
export interface PersonLife extends Person {
  born?: string;
  /** 粗略周岁；未知为 -1 */
  age?: number;
  /** 已逝（含剧情里被置 dead_<id> 的人物）：只显示生平与「已逝」印章，不给关系标签与互动 */
  deceased?: boolean;
  /** 尚未出生：1940-06 的小温斯顿。不进人物列表，也没有任何互动 */
  unborn?: boolean;
  /** 外国政要：只能书面往来 */
  foreign?: boolean;
  relation_tier?: string;
  relation_label?: string;
  relation_tone?: 'warm' | 'plain' | 'cool' | 'hostile' | string;
}

export function lifeOf(p: Person): PersonLife {
  return p as PersonLife;
}

export function isDeceased(p: Person): boolean {
  const l = lifeOf(p);
  return l.deceased === true || !p.alive || p.where === 'gone';
}

export function isUnborn(p: Person): boolean {
  return lifeOf(p).unborn === true;
}

/** 人物列表用：未出生者不出现。 */
export function isVisible(p: Person): boolean {
  return !isUnborn(p);
}

export interface RelationBadge {
  label: string;
  tone: 'warm' | 'plain' | 'cool' | 'hostile';
  /** 映射到既有徽章样式：favored / neutral / disliked */
  feel: 'favored' | 'neutral' | 'disliked';
  tip: string;
}

const FAMILY_FALLBACK: Record<string, string> = { favored: '亲近', neutral: '挂念', disliked: '疏远' };
const OTHER_FALLBACK: Record<string, string> = { favored: '投契', neutral: '客气', disliked: '存疑' };

const TONE_TIP: Record<string, string> = {
  warm: '相处时有暖意：说话不必字字掂量',
  plain: '客气往来：分寸之内，无功无过',
  cool: '已有隔阂：话不投机，礼数还在',
  hostile: '积怨已深：见面多半不欢而散',
};

/**
 * 关系标签：家人与非家人各用一套克制的词表；已逝 / 未出生者一律不给标签（返回 null）。
 */
export function relationBadge(p: Person, isFamily: boolean): RelationBadge | null {
  if (isDeceased(p) || isUnborn(p)) return null;
  const l = lifeOf(p);
  if (p.id === 'churchill' || p.churchill_feel === 'self') return null;
  let label = l.relation_label ?? '';
  let tone = (l.relation_tone ?? '') as RelationBadge['tone'];
  if (!label) {
    const raw = p.churchill_feel ?? 'neutral';
    label = (isFamily ? FAMILY_FALLBACK : OTHER_FALLBACK)[raw] ?? (isFamily ? '挂念' : '客气');
    tone = raw === 'favored' ? 'warm' : raw === 'disliked' ? 'cool' : 'plain';
  }
  if (tone !== 'warm' && tone !== 'plain' && tone !== 'cool' && tone !== 'hostile') tone = 'plain';
  const feel = tone === 'warm' ? 'favored' : tone === 'hostile' ? 'disliked' : 'neutral';
  return { label, tone, feel, tip: TONE_TIP[tone] ?? '' };
}

export function whereZh(p: Person): string {
  const w = p.where_zh || p.where;
  return WHERE_ZH[w] ?? w;
}

/** 肖像：照片 + 设计过的字母印章回退（不是灰块）。 */
export function portrait(p: Person, cls = 'portrait'): HTMLElement {
  const initial = (p.short || p.name || '？').trim().charAt(0);
  const img = h('img', { class: `${cls}__img`, alt: p.name, decoding: 'async', loading: 'lazy' });
  const el = h(
    'div',
    { class: cls, dataset: { mood: moodLevel(p.mood) } },
    h('div', { class: `${cls}__seal`, 'aria-hidden': 'true' }, h('span', null, initial)),
    img,
    h('span', { class: `${cls}__gloss`, 'aria-hidden': 'true' }),
  );
  img.addEventListener('load', () => el.classList.add('has-img'));
  img.addEventListener('error', () => {
    el.classList.remove('has-img');
    img.removeAttribute('src');
  });
  if (p.portrait) img.src = `/assets/portraits/${encodeURIComponent(p.portrait)}.jpg`;
  return el;
}

/** 四维关系条：信任 / 敬重 / 亲密 / 怨恨。 */
export function relBars(p: Person): HTMLElement {
  const row = (k: string, v: number, level: string): HTMLElement =>
    h(
      'div.rel',
      null,
      h('span.rel__k', null, k),
      h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${Math.max(2, Math.min(100, v))}%` })),
      h('span.rel__v.t-num', null, String(Math.round(v))),
    );
  return h(
    'div.rels',
    null,
    row('信任', p.trust, p.trust >= 60 ? 'ok' : p.trust >= 40 ? 'warn' : 'bad'),
    row('敬重', p.respect, p.respect >= 60 ? 'ok' : p.respect >= 40 ? 'warn' : 'bad'),
    row('亲密', p.intimacy, p.intimacy >= 60 ? 'ok' : p.intimacy >= 40 ? 'warn' : 'bad'),
    row('怨恨', p.resentment, p.resentment >= 40 ? 'bad' : p.resentment >= 20 ? 'warn' : 'ok'),
  );
}
