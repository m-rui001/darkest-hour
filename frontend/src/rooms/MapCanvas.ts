// 地图画布：纸面地图 + 区域着色 + 铅笔战线 + 图钉 + 细绳航线 + 黄铜计数器。
// 坐标系为地图空间，尺寸一律从 data.meta.width / height 读取（当前资产 3200×2000，含苏联纵深与大西洋）；
// 支持拖拽平移、滚轮缩放、悬停信息卡（区域 / 兵种棋子 / 舰队船团）、点击选中与战区高亮。
import type { Component } from '../store';
import { store } from '../store';
import { h } from '../dom';
import { icon } from '../ui/icons';
import type { ActiveBattle, BattleKind, Front, MapData, MapRegion, Naval, Region, State, Unit } from '../types';
import { colorOf, COUNTRY_ZH, loadMap, TERRAIN_ZH } from './mapData';
import { drawPiece, drawShipTopDown, iconKindOf } from './mapArt';
import type { IconKind } from './mapArt';
import { POSTURE_ZH } from '../util/format';
import { battleIdOf, battleProgressOf, bulletinOf, intelMarksOf, modifierDir, recentTerritoryChanges } from '../util/v2';
import type { IntelMark } from '../types';

const INK = '#1a1714';
const PAPER = '#d9c7a0';
const CREAM = '#efe6d2';
const SEA = '#c4cabb';
const BRASS = '#b08d3e';
const BRASS_HI = '#c9a24a';
const RED = '#a3221a';
const KAI = '"LXGW WenKai","Kaiti SC","KaiTi","STKaiti","Source Han Serif SC",serif';
const SANS = '"Source Han Sans SC","Noto Sans SC","PingFang SC","Microsoft YaHei",sans-serif';

const UNIT_FACE: Record<string, { bg: string; fg: string }> = {
  GBR: { bg: '#b08d3e', fg: '#1a1714' },
  GER: { bg: '#5b6166', fg: '#efe6d2' },
  ITA: { bg: '#5f7f5a', fg: '#efe6d2' },
  SOV: { bg: '#7a2f2a', fg: '#efe6d2' },
};
const UNIT_FACE_DEFAULT = { bg: '#7b6a4a', fg: '#efe6d2' };

const UNIT_TYPE_ZH: Record<string, string> = { infantry: '步兵', armored: '装甲', air: '空军', naval: '舰艇', fleet: '舰艇' };

/* ---------------------------------------------------------------------------
 * 棋子美术：国旗条、兵种剪影、兵力条。
 * 全部用路径画，不依赖任何位图——放大到 600% 也不糊。
 * ------------------------------------------------------------------------- */

/** 圆角矩形路径（老浏览器没有 roundRect）。 */
function rr(ctx: CanvasRenderingContext2D, x: number, y: number, w: number, h: number, r: number): void {
  const k = Math.min(r, w / 2, h / 2);
  ctx.beginPath();
  ctx.moveTo(x + k, y);
  ctx.lineTo(x + w - k, y);
  ctx.quadraticCurveTo(x + w, y, x + w, y + k);
  ctx.lineTo(x + w, y + h - k);
  ctx.quadraticCurveTo(x + w, y + h, x + w - k, y + h);
  ctx.lineTo(x + k, y + h);
  ctx.quadraticCurveTo(x, y + h, x, y + h - k);
  ctx.lineTo(x, y + k);
  ctx.quadraticCurveTo(x, y, x + k, y);
  ctx.closePath();
}

/**
 * 国旗条：画在棋子左侧的一条窄旗。只用色块与十字，不画任何带争议的符号。
 * 尺寸很小时（高 < 10px）退化成三段色带。
 */
function drawFlag(ctx: CanvasRenderingContext2D, owner: string, x: number, y: number, w: number, h: number): void {
  ctx.save();
  ctx.beginPath();
  ctx.rect(x, y, w, h);
  ctx.clip();
  const band = (yy: number, hh: number, c: string): void => { ctx.fillStyle = c; ctx.fillRect(x, y + yy * h, w, hh * h); };
  const vband = (xx: number, ww: number, c: string): void => { ctx.fillStyle = c; ctx.fillRect(x + xx * w, y, ww * w, h); };
  switch (owner) {
    case 'GBR': {
      // 蓝底 + 白斜十字 + 红正十字（米字旗的简化版）
      ctx.fillStyle = '#1f3a6b'; ctx.fillRect(x, y, w, h);
      ctx.strokeStyle = '#efe6d2'; ctx.lineWidth = Math.max(1, h * 0.16);
      ctx.beginPath(); ctx.moveTo(x, y); ctx.lineTo(x + w, y + h); ctx.moveTo(x + w, y); ctx.lineTo(x, y + h); ctx.stroke();
      ctx.strokeStyle = '#efe6d2'; ctx.lineWidth = Math.max(1.4, h * 0.3);
      ctx.beginPath(); ctx.moveTo(x + w / 2, y); ctx.lineTo(x + w / 2, y + h); ctx.moveTo(x, y + h / 2); ctx.lineTo(x + w, y + h / 2); ctx.stroke();
      ctx.strokeStyle = '#a3221a'; ctx.lineWidth = Math.max(1, h * 0.17);
      ctx.beginPath(); ctx.moveTo(x + w / 2, y); ctx.lineTo(x + w / 2, y + h); ctx.moveTo(x, y + h / 2); ctx.lineTo(x + w, y + h / 2); ctx.stroke();
      break;
    }
    case 'GER': band(0, 1 / 3, '#1a1714'); band(1 / 3, 1 / 3, '#efe6d2'); band(2 / 3, 1 / 3, '#a3221a'); break;
    case 'ITA': vband(0, 1 / 3, '#3f6b46'); vband(1 / 3, 1 / 3, '#efe6d2'); vband(2 / 3, 1 / 3, '#a3221a'); break;
    case 'FRA': vband(0, 1 / 3, '#27407a'); vband(1 / 3, 1 / 3, '#efe6d2'); vband(2 / 3, 1 / 3, '#a3221a'); break;
    case 'SOV': {
      ctx.fillStyle = '#a3221a'; ctx.fillRect(x, y, w, h);
      // 一颗黄星（太小的时候就是一个点）
      const cx = x + w * 0.32, cy = y + h * 0.3, r = Math.max(1.2, h * 0.16);
      ctx.fillStyle = '#d8b24a';
      ctx.beginPath();
      for (let i = 0; i < 10; i++) {
        const a = -Math.PI / 2 + (i * Math.PI) / 5;
        const rad = i % 2 === 0 ? r : r * 0.42;
        const px = cx + Math.cos(a) * rad, py = cy + Math.sin(a) * rad;
        if (i === 0) ctx.moveTo(px, py); else ctx.lineTo(px, py);
      }
      ctx.closePath(); ctx.fill();
      break;
    }
    case 'USA': {
      for (let i = 0; i < 7; i++) band(i / 7, 1 / 7, i % 2 === 0 ? '#a3221a' : '#efe6d2');
      ctx.fillStyle = '#27407a'; ctx.fillRect(x, y, w * 0.46, h * 0.55);
      break;
    }
    default: band(0, 1 / 2, '#7b6a4a'); band(1 / 2, 1 / 2, '#efe6d2');
  }
  ctx.restore();
}

/**
 * 兵种剪影，画在 (x,y,w,h) 的盒子里，fg 是墨色。
 * infantry 交叉步枪 / armored 坦克 / air 飞机 / naval 军舰 / artillery 火炮。
 */
function drawUnitIcon(ctx: CanvasRenderingContext2D, type: string, x: number, y: number, w: number, h: number, fg: string): void {
  ctx.save();
  ctx.translate(x, y);
  ctx.strokeStyle = fg;
  ctx.fillStyle = fg;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  const lw = Math.max(1, h * 0.085);
  ctx.lineWidth = lw;
  switch (type) {
    case 'armored': {
      // 履带
      rr(ctx, w * 0.04, h * 0.62, w * 0.92, h * 0.26, h * 0.13); ctx.fill();
      // 车体
      ctx.beginPath();
      ctx.moveTo(w * 0.1, h * 0.62); ctx.lineTo(w * 0.2, h * 0.4); ctx.lineTo(w * 0.86, h * 0.4); ctx.lineTo(w * 0.94, h * 0.62);
      ctx.closePath(); ctx.fill();
      // 炮塔与炮管
      rr(ctx, w * 0.3, h * 0.2, w * 0.34, h * 0.24, h * 0.07); ctx.fill();
      ctx.lineWidth = lw * 1.25;
      ctx.beginPath(); ctx.moveTo(w * 0.62, h * 0.31); ctx.lineTo(w * 0.98, h * 0.25); ctx.stroke();
      break;
    }
    case 'air': {
      // 俯视飞机：机身 + 主翼 + 尾翼
      ctx.beginPath();
      ctx.moveTo(w * 0.5, h * 0.02);
      ctx.quadraticCurveTo(w * 0.58, h * 0.2, w * 0.56, h * 0.45);
      ctx.lineTo(w * 0.98, h * 0.66); ctx.lineTo(w * 0.98, h * 0.78); ctx.lineTo(w * 0.56, h * 0.68);
      ctx.lineTo(w * 0.55, h * 0.84); ctx.lineTo(w * 0.72, h * 0.94); ctx.lineTo(w * 0.72, h * 0.99);
      ctx.lineTo(w * 0.5, h * 0.93); ctx.lineTo(w * 0.28, h * 0.99); ctx.lineTo(w * 0.28, h * 0.94);
      ctx.lineTo(w * 0.45, h * 0.84); ctx.lineTo(w * 0.44, h * 0.68);
      ctx.lineTo(w * 0.02, h * 0.78); ctx.lineTo(w * 0.02, h * 0.66); ctx.lineTo(w * 0.44, h * 0.45);
      ctx.quadraticCurveTo(w * 0.42, h * 0.2, w * 0.5, h * 0.02);
      ctx.closePath(); ctx.fill();
      break;
    }
    case 'naval': {
      // 侧视军舰：船体 + 舰桥 + 烟囱 + 主炮
      ctx.beginPath();
      ctx.moveTo(w * 0.02, h * 0.62);
      ctx.lineTo(w * 0.98, h * 0.62);
      ctx.quadraticCurveTo(w * 0.9, h * 0.86, w * 0.76, h * 0.9);
      ctx.lineTo(w * 0.16, h * 0.9);
      ctx.quadraticCurveTo(w * 0.06, h * 0.84, w * 0.02, h * 0.62);
      ctx.closePath(); ctx.fill();
      ctx.fillRect(w * 0.36, h * 0.34, w * 0.24, h * 0.28);        // 舰桥
      ctx.fillRect(w * 0.5, h * 0.14, w * 0.1, h * 0.22);         // 桅杆
      ctx.fillRect(w * 0.2, h * 0.46, w * 0.1, h * 0.16);         // 后炮
      ctx.lineWidth = lw * 1.1;
      ctx.beginPath(); ctx.moveTo(w * 0.24, h * 0.5); ctx.lineTo(w * 0.06, h * 0.42); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(w * 0.66, h * 0.5); ctx.lineTo(w * 0.86, h * 0.42); ctx.stroke();
      break;
    }
    case 'artillery': {
      // 野战炮：炮管 + 炮架 + 车轮
      ctx.lineWidth = lw * 1.5;
      ctx.beginPath(); ctx.moveTo(w * 0.1, h * 0.3); ctx.lineTo(w * 0.82, h * 0.58); ctx.stroke();
      ctx.lineWidth = lw * 1.2;
      ctx.beginPath(); ctx.moveTo(w * 0.3, h * 0.44); ctx.lineTo(w * 0.5, h * 0.86); ctx.stroke();
      ctx.lineWidth = lw;
      ctx.beginPath(); ctx.arc(w * 0.56, h * 0.72, h * 0.2, 0, Math.PI * 2); ctx.stroke();
      ctx.beginPath(); ctx.arc(w * 0.56, h * 0.72, h * 0.05, 0, Math.PI * 2); ctx.fill();
      break;
    }
    default: {
      // 交叉步枪：两根斜杆 + 枪托
      ctx.lineWidth = lw * 1.35;
      ctx.beginPath(); ctx.moveTo(w * 0.1, h * 0.14); ctx.lineTo(w * 0.86, h * 0.82); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(w * 0.9, h * 0.14); ctx.lineTo(w * 0.14, h * 0.82); ctx.stroke();
      // 枪托（两根杆的末端各加一块）
      ctx.beginPath(); ctx.moveTo(w * 0.86, h * 0.82); ctx.lineTo(w * 0.98, h * 0.94); ctx.lineTo(w * 0.74, h * 0.94); ctx.closePath(); ctx.fill();
      ctx.beginPath(); ctx.moveTo(w * 0.14, h * 0.82); ctx.lineTo(w * 0.02, h * 0.94); ctx.lineTo(w * 0.26, h * 0.94); ctx.closePath(); ctx.fill();
    }
  }
  ctx.restore();
}


/** 区域集合（按 id）。 */
interface WarIndex {
  region: Map<string, Region>;
  units: Map<string, Unit[]>;
}

function indexWar(s: State): WarIndex {
  const region = new Map<string, Region>();
  for (const r of s.war.regions) region.set(r.id, r);
  const units = new Map<string, Unit[]>();
  for (const u of s.war.units) {
    const list = units.get(u.region) ?? [];
    list.push(u);
    units.set(u.region, list);
  }
  return { region, units };
}

/** 契约里 poly 是"环的数组"；有的数据给的是单环。两种都吃。 */
function ringsOf(poly: number[][] | number[][][]): number[][][] {
  if (!poly || !poly.length) return [];
  const first = poly[0] as unknown as number[] | number[][];
  return Array.isArray(first[0]) ? (poly as number[][][]) : [poly as number[][]];
}

function pointInPoly(px: number, py: number, poly: number[][]): boolean {
  let inside = false;
  for (let i = 0, j = poly.length - 1; i < poly.length; j = i++) {
    const xi = poly[i][0], yi = poly[i][1];
    const xj = poly[j][0], yj = poly[j][1];
    if (yi > py !== yj > py && px < ((xj - xi) * (py - yi)) / (yj - yi + 1e-9) + xi) inside = !inside;
  }
  return inside;
}

type Point2 = [number, number];

function pointOnSegment(point: Point2, start: Point2, end: Point2, epsilon = 1e-7): boolean {
  const cross = (end[0] - start[0]) * (point[1] - start[1]) - (end[1] - start[1]) * (point[0] - start[0]);
  if (Math.abs(cross) > epsilon) return false;
  return point[0] >= Math.min(start[0], end[0]) - epsilon
    && point[0] <= Math.max(start[0], end[0]) + epsilon
    && point[1] >= Math.min(start[1], end[1]) - epsilon
    && point[1] <= Math.max(start[1], end[1]) + epsilon;
}

function segmentsIntersect(firstStart: Point2, firstEnd: Point2, secondStart: Point2, secondEnd: Point2): boolean {
  const orientation = (start: Point2, end: Point2, point: Point2): number =>
    (end[0] - start[0]) * (point[1] - start[1]) - (end[1] - start[1]) * (point[0] - start[0]);
  const first = orientation(firstStart, firstEnd, secondStart);
  const second = orientation(firstStart, firstEnd, secondEnd);
  const third = orientation(secondStart, secondEnd, firstStart);
  const fourth = orientation(secondStart, secondEnd, firstEnd);
  const epsilon = 1e-7;
  if (Math.abs(first) <= epsilon && pointOnSegment(secondStart, firstStart, firstEnd)) return true;
  if (Math.abs(second) <= epsilon && pointOnSegment(secondEnd, firstStart, firstEnd)) return true;
  if (Math.abs(third) <= epsilon && pointOnSegment(firstStart, secondStart, secondEnd)) return true;
  if (Math.abs(fourth) <= epsilon && pointOnSegment(firstEnd, secondStart, secondEnd)) return true;
  return (first > 0) !== (second > 0) && (third > 0) !== (fourth > 0);
}

function pointToSegmentDistance(point: Point2, start: Point2, end: Point2): number {
  const deltaX = end[0] - start[0];
  const deltaY = end[1] - start[1];
  const lengthSquared = deltaX * deltaX + deltaY * deltaY;
  if (lengthSquared <= 1e-12) return Math.hypot(point[0] - start[0], point[1] - start[1]);
  const ratio = Math.max(0, Math.min(1, ((point[0] - start[0]) * deltaX + (point[1] - start[1]) * deltaY) / lengthSquared));
  return Math.hypot(point[0] - (start[0] + deltaX * ratio), point[1] - (start[1] + deltaY * ratio));
}

function segmentToSegmentDistance(firstStart: Point2, firstEnd: Point2, secondStart: Point2, secondEnd: Point2): number {
  if (segmentsIntersect(firstStart, firstEnd, secondStart, secondEnd)) return 0;
  return Math.min(
    pointToSegmentDistance(firstStart, secondStart, secondEnd),
    pointToSegmentDistance(firstEnd, secondStart, secondEnd),
    pointToSegmentDistance(secondStart, firstStart, firstEnd),
    pointToSegmentDistance(secondEnd, firstStart, firstEnd),
  );
}

function boxIntersectsRing(minX: number, minY: number, maxX: number, maxY: number, ring: number[][]): boolean {
  if (ring.length < 3) return false;
  const corners: Point2[] = [[minX, minY], [maxX, minY], [maxX, maxY], [minX, maxY]];
  if (corners.some((corner) => pointInPoly(corner[0], corner[1], ring))) return true;
  if (ring.some(([pointX, pointY]) => pointX >= minX && pointX <= maxX && pointY >= minY && pointY <= maxY)) return true;
  for (let index = 0; index < ring.length; index++) {
    const start = ring[index] as Point2;
    const end = ring[(index + 1) % ring.length] as Point2;
    for (let cornerIndex = 0; cornerIndex < corners.length; cornerIndex++) {
      if (segmentsIntersect(start, end, corners[cornerIndex], corners[(cornerIndex + 1) % corners.length])) return true;
    }
  }
  return false;
}

function circleIntersectsRing(centerX: number, centerY: number, radius: number, ring: number[][]): boolean {
  if (ring.length < 3) return false;
  if (pointInPoly(centerX, centerY, ring)) return true;
  const center: Point2 = [centerX, centerY];
  for (let index = 0; index < ring.length; index++) {
    const start = ring[index] as Point2;
    const end = ring[(index + 1) % ring.length] as Point2;
    if (pointToSegmentDistance(center, start, end) <= radius) return true;
  }
  return false;
}

function segmentIntersectsRing(start: Point2, end: Point2, ring: number[][]): boolean {
  if (ring.length < 3) return false;
  if (pointInPoly(start[0], start[1], ring) || pointInPoly(end[0], end[1], ring)) return true;
  for (let index = 0; index < ring.length; index++) {
    if (segmentsIntersect(start, end, ring[index] as Point2, ring[(index + 1) % ring.length] as Point2)) return true;
  }
  return false;
}

function segmentDistanceToRing(start: Point2, end: Point2, ring: number[][]): number {
  let distance = Infinity;
  for (let index = 0; index < ring.length; index++) {
    distance = Math.min(distance, segmentToSegmentDistance(start, end, ring[index] as Point2, ring[(index + 1) % ring.length] as Point2));
  }
  return distance;
}

interface LandRing {
  ring: number[][];
  minX: number; minY: number; maxX: number; maxY: number;
}

interface NavGrid {
  cell: number; cols: number; rows: number;
  walkable: Uint8Array;
}

interface SeaRoute {
  points: [number, number][];
  cumulative: number[];
  total: number;
}

interface RoutePoint {
  x: number; y: number; angle: number;
}

interface ShipPose {
  x: number; y: number; length: number; width: number; angle: number;
  kind: IconKind;
  tint: string;
}

interface NavalLayout {
  poses: ShipPose[];
  label: { x: number; y: number; width: number; height: number } | null;
  bounds: { x: number; y: number; w: number; h: number };
}

function shipExtentRadius(length: number, width: number, px: number): number {
  return Math.hypot(length * 2.4, width * 1.1) + px * 1.5;
}

/** A* 用的最小堆；score 与节点索引分开存，避免每帧分配对象。 */
class ScoreHeap {
  private readonly ids: number[] = [];

  constructor(private readonly score: Float32Array) {}

  get size(): number { return this.ids.length; }

  push(id: number): void {
    this.ids.push(id);
    let index = this.ids.length - 1;
    while (index > 0) {
      const parent = (index - 1) >> 1;
      if (this.score[this.ids[parent]] <= this.score[this.ids[index]]) break;
      [this.ids[parent], this.ids[index]] = [this.ids[index], this.ids[parent]];
      index = parent;
    }
  }

  pop(): number | undefined {
    if (!this.ids.length) return undefined;
    const top = this.ids[0];
    const last = this.ids.pop();
    if (last === undefined || !this.ids.length) return top;
    this.ids[0] = last;
    let index = 0;
    for (;;) {
      const left = index * 2 + 1;
      const right = left + 1;
      let smallest = index;
      if (left < this.ids.length && this.score[this.ids[left]] < this.score[this.ids[smallest]]) smallest = left;
      if (right < this.ids.length && this.score[this.ids[right]] < this.score[this.ids[smallest]]) smallest = right;
      if (smallest === index) break;
      [this.ids[smallest], this.ids[index]] = [this.ids[index], this.ids[smallest]];
      index = smallest;
    }
    return top;
  }
}

/** 精确多边形路径（不抖）：填色与边界都用它，相邻区域才能严丝合缝。 */
const plainCache = new Map<string, Path2D>();
function plainPath2D(poly: number[][] | number[][][]): Path2D {
  const key = `${poly.length}|${(poly[0] as number[])[0]}|${(poly[0] as number[])[1]}|${(poly[0] as number[])[1]}`;
  const hit = plainCache.get(key);
  if (hit) return hit;
  const p = new Path2D();
  for (const ring of ringsOf(poly)) {
    for (let i = 0; i < ring.length; i++) {
      const [x, y] = ring[i];
      if (i === 0) p.moveTo(x, y);
      else p.lineTo(x, y);
    }
    p.closePath();
  }
  plainCache.set(key, p);
  return p;
}

/** 区域多边形的包围盒（地图空间）：失守 / 光复小旗与交火标徽都靠它找位置。 */
function boundsOfRegion(r: MapRegion): { x0: number; y0: number; x1: number; y1: number } | null {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const ring of ringsOf(r.poly)) {
    for (const [x, y] of ring) {
      if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
      if (x < x0) x0 = x;
      if (y < y0) y0 = y;
      if (x > x1) x1 = x;
      if (y > y1) y1 = y;
    }
  }
  return Number.isFinite(x0) ? { x0, y0, x1, y1 } : null;
}

/** 点到线段的距离平方。 */
function distSeg2(px: number, py: number, ax: number, ay: number, bx: number, by: number): number {
  const dx = bx - ax, dy = by - ay;
  const l2 = dx * dx + dy * dy;
  const t = l2 > 0 ? Math.max(0, Math.min(1, ((px - ax) * dx + (py - ay) * dy) / l2)) : 0;
  const qx = ax + dx * t - px, qy = ay + dy * t - py;
  return qx * qx + qy * qy;
}

/**
 * 相邻区域之间的共享边界：A 的哪些边段贴着 B 的边界。
 * 加载时算一次并缓存；国界（控制者不同）用它画粗线，省界（控制者相同）画淡线。
 */
function sharedSegs(a: MapRegion, b: MapRegion, tol = 4): number[][][] {
  const out: number[][][] = [];
  const cell = 24;
  const grid = new Map<number, number[][]>();
  for (const ring of ringsOf(b.poly)) {
    for (let i = 0; i + 1 < ring.length; i++) {
      const s = [ring[i][0], ring[i][1], ring[i + 1][0], ring[i + 1][1]];
      const x0 = Math.floor(Math.min(s[0], s[2]) / cell), x1 = Math.floor(Math.max(s[0], s[2]) / cell);
      const y0 = Math.floor(Math.min(s[1], s[3]) / cell), y1 = Math.floor(Math.max(s[1], s[3]) / cell);
      for (let gx = x0; gx <= x1; gx++) for (let gy = y0; gy <= y1; gy++) {
        const k = gx * 4096 + gy;
        const list = grid.get(k);
        if (list) list.push(s);
        else grid.set(k, [s]);
      }
    }
  }
  const tol2 = tol * tol;
  for (const ring of ringsOf(a.poly)) {
    for (let i = 0; i + 1 < ring.length; i++) {
      const [ax, ay] = ring[i];
      const [bx, by] = ring[i + 1];
      const mx = (ax + bx) / 2, my = (ay + by) / 2;
      const gx = Math.floor(mx / cell), gy = Math.floor(my / cell);
      let near = false;
      for (let ix = gx - 1; ix <= gx + 1 && !near; ix++) for (let iy = gy - 1; iy <= gy + 1 && !near; iy++) {
        const list = grid.get(ix * 4096 + iy);
        if (!list) continue;
        for (const s of list) {
          if (distSeg2(mx, my, s[0], s[1], s[2], s[3]) <= tol2) { near = true; break; }
        }
      }
      if (near) out.push([[ax, ay], [bx, by]]);
    }
  }
  return out;
}

/** 手绘感折线：每一段略微抖动，两遍描线。 */
/** 手抖墨线路径：按 (poly, wobble, seed) 缓存成 Path2D，每帧只做 fill/stroke，不再逐点重算。 */
const pathCache = new Map<string, Path2D>();

function inkPath2D(poly: number[][] | number[][][], wobble: number, seed: number): Path2D {
  const key = `${wobble}|${seed}|${poly.length}|${(poly[0] as number[])[0]}|${(poly[0] as number[])[1]}`;
  const hit = pathCache.get(key);
  if (hit) return hit;
  const p = new Path2D();
  const rings = ringsOf(poly);
  for (let r = 0; r < rings.length; r++) {
    const ring = rings[r];
    for (let i = 0; i < ring.length; i++) {
      const [x, y] = ring[i];
      const j = Math.sin(seed * 12.9898 + i * 78.233 + r * 3.7) * wobble;
      if (i === 0) p.moveTo(x + j, y - j);
      else p.lineTo(x + j, y - j);
    }
    p.closePath();
  }
  pathCache.set(key, p);
  return p;
}

function inkPath(ctx: CanvasRenderingContext2D, poly: number[][] | number[][][], wobble: number, seed: number): void {
  ctx.beginPath();
  const rings = ringsOf(poly);
  for (let r = 0; r < rings.length; r++) {
    const ring = rings[r];
    for (let i = 0; i < ring.length; i++) {
      const [x, y] = ring[i];
      const j = Math.sin(seed * 12.9898 + i * 78.233 + r * 3.7) * wobble;
      if (i === 0) ctx.moveTo(x + j, y - j);
      else ctx.lineTo(x + j, y - j);
    }
    ctx.closePath();
  }
}

/** 战局指纹：只取地图真正会画出来的字段，变了才值得重绘。 */
function warSig(s: { war: { regions: Region[]; fronts: Front[]; units: Unit[]; naval: Naval } }): string {
  const w = s.war;
  let out = '';
  for (const r of w.regions) out += `${r.id}:${r.controller}:${r.supply};`;
  for (const f of w.fronts) out += `${f.a}>${f.b}:${f.attacker}:${f.progress.toFixed(1)}:${f.active ? 1 : 0};`;
  for (const u of w.units) out += `${u.id}:${u.region}:${Math.round(u.strength)};`;
  for (const c of w.naval.convoys) out += `${c.id}:${c.progress.toFixed(2)};`;
  return out;
}

/** 战况标注指纹：交火标徽与失守 / 光复闪边只在战报真的变了时才重画。 */
function bulletinSig(s: State): string {
  const b = bulletinOf(s);
  if (!b) return '';
  let out = b.date;
  for (const x of b.active_battles) out += `|${x.region_id}:${(x.intensity ?? 0).toFixed(2)}`;
  for (const c of recentTerritoryChanges(s)) out += `|${c.region_id}:${c.fell ? 1 : 0}:${c.day ?? ''}`;
  return out;
}

/** 纸面噪声：一次性生成，之后按 pattern 平铺（屏幕空间，不随缩放变形）。 */
function paperPattern(ctx: CanvasRenderingContext2D): CanvasPattern | null {
  const c = document.createElement('canvas');
  c.width = 320;
  c.height = 320;
  const g = c.getContext('2d');
  if (!g) return null;
  g.fillStyle = PAPER;
  g.fillRect(0, 0, 320, 320);
  for (let i = 0; i < 2600; i++) {
    const x = (hash1(i * 3 + 1) * 320) | 0;
    const y = (hash1(i * 7 + 5) * 320) | 0;
    const a = hash1(i * 11 + 3);
    g.fillStyle = a > 0.5 ? `rgba(60,44,24,${0.05 + a * 0.07})` : `rgba(255,246,222,${0.06 + a * 0.08})`;
    g.fillRect(x, y, 1 + ((a * 2) | 0), 1);
  }
  for (let i = 0; i < 90; i++) {
    const x = hash1(i * 13) * 320;
    const y = hash1(i * 17 + 9) * 320;
    g.strokeStyle = `rgba(70,52,28,${0.05 + hash1(i) * 0.06})`;
    g.lineWidth = 0.7;
    g.beginPath();
    g.moveTo(x, y);
    g.lineTo(x + (hash1(i * 5) - 0.5) * 60, y + (hash1(i * 9) - 0.5) * 14);
    g.stroke();
  }
  return ctx.createPattern(c, 'repeat');
}

function hash1(n: number): number {
  const x = Math.sin(n * 127.1 + 311.7) * 43758.5453;
  return x - Math.floor(x);
}

export type MapMode = 'control' | 'supply' | 'force';
const MAP_MODES: [MapMode, string][] = [['control', '控制者'], ['supply', '补给'], ['force', '兵力']];

/** 补给色：1 充裕（蓝）→ 0.7 紧张（黄）→ 0.4 断供（红）。 */
function supplyColor(v: number): string {
  const stops: [number, [number, number, number]][] = [[0.4, [163, 34, 26]], [0.7, [201, 162, 74]], [1.0, [63, 127, 166]]];
  const x = Math.max(0.4, Math.min(1, v));
  for (let i = 0; i + 1 < stops.length; i++) {
    const [x0, c0] = stops[i], [x1, c1] = stops[i + 1];
    if (x <= x1) {
      const t = (x - x0) / (x1 - x0);
      return `rgb(${Math.round(c0[0] + (c1[0] - c0[0]) * t)},${Math.round(c0[1] + (c1[1] - c0[1]) * t)},${Math.round(c0[2] + (c1[2] - c0[2]) * t)})`;
    }
  }
  return 'rgb(63,127,166)';
}

/** 兵力比色：1 我方占优（绿）→ 0.5 争夺（黄）→ 0 敌方占优（红）。 */
function forceColor(ratio: number): string {
  const stops: [number, [number, number, number]][] = [[0, [163, 34, 26]], [0.5, [201, 162, 74]], [1, [79, 138, 91]]];
  const x = Math.max(0, Math.min(1, ratio));
  for (let i = 0; i + 1 < stops.length; i++) {
    const [x0, c0] = stops[i], [x1, c1] = stops[i + 1];
    if (x <= x1) {
      const t = (x - x0) / (x1 - x0);
      return `rgb(${Math.round(c0[0] + (c1[0] - c0[0]) * t)},${Math.round(c0[1] + (c1[1] - c0[1]) * t)},${Math.round(c0[2] + (c1[2] - c0[2]) * t)})`;
    }
  }
  return 'rgb(79,138,91)';
}

const ALLIED = new Set(['GBR', 'USA', 'FRA', 'SOV']);
const AXIS = new Set(['GER', 'ITA', 'JPN']);

export interface MapCanvas extends Component {
  select(id: string | null): void;
  zoomBy(f: number): void;
  reset(): void;
  /** 聚焦到若干区域（按 id 前缀匹配），用于无鼠标时的快速定位 */
  focusOn(prefixes: string[]): void;
  /** 聚焦并高亮整个战区：驻军归属与区域前缀映射出的全部区域都参与包络。 */
  focusTheater(theaterId: string): void;
  /** 聚焦并高亮后端下发的一组管辖地区（战区卡片点击用；海区也算）。 */
  focusRegions(regionIds: string[], theaterId?: string | null): void;
  /** 战报 / 要务一键定位：飞到指定区域、包络放大、描金边并亮一圈定位光圈。 */
  focusRegion(regionId: string): void;
  /** 战区高亮变化回调（点击空白处会清空）。 */
  onTheaterFocus(cb: (theaterId: string | null) => void): void;
  /** 右侧被抽屉占掉的宽度（屏幕像素）：主视图在剩下的区域里居中 */
  setInset(right: number): void;
  /** 切换地图模式（控制者 / 补给 / 兵力） */
  setMode(m: MapMode): void;
  /** 当前缩放相对主视图的倍数（1 = 主视图） */
  zoom(): number;
  /** 视图每变一次就回调一次（缩放读数用） */
  onView(cb: (rel: number) => void): void;
}

const THEATER_PREFIXES: [string[], string][] = [
  [['uk_', 'eire', 'is', 'fo'], 'home'],
  [['fr_', 'be_', 'nl_', 'lu', 'de_', 'ch'], 'france'],
  [['no_', 'se_', 'dk', 'fi', 'pl_', 'baltic', 'by', 'ua_'], 'atlantic'],
  [['it_', 'gr_', 'mt', 'gi', 'cy', 'yu_', 'al', 'es_', 'pt', 'tn', 'dz', 'ma'], 'mediterranean'],
  [['eg_', 'ly_', 'sy', 'pa', 'iq', 'ir', 'tr_'], 'middle_east'],
  [['su_', 'sk'], 'eastern'],
];

function theaterOfRegion(regionId: string): string | null {
  for (const [prefixes, theaterId] of THEATER_PREFIXES) {
    if (prefixes.some((prefix) => regionId.startsWith(prefix))) return theaterId;
  }
  return null;
}

export function MapCanvas(): MapCanvas {
  const canvas = h('canvas.mapc__canvas', { 'aria-label': '战区地图' }) as HTMLCanvasElement;
  const tip = h('div.mapc__tip', { hidden: true });
  const stage = h('div.mapc', null, canvas, tip);
  const ctx = canvas.getContext('2d');

  let data: MapData | null = null;
  let lastWarSig = '';
  let lastBulletinSig = '';
  let synthetic = true;
  let loaded = false;
  let baseImg: HTMLImageElement | null = null;
  let mapMode: MapMode = 'control';
  let shared: { a: string; b: string; segs: number[][][] }[] = [];
  // 地形底图（Natural Earth 公有领域晕渲，按地图空间重投影）：加载失败时回退到纸面
  if (typeof Image !== 'undefined') {
    const img = new Image();
    img.decoding = 'async';
    img.onload = () => { baseImg = img; schedule(); };
    img.onerror = () => { baseImg = null; };
    img.src = '/assets/map/basemap.jpg';
  }
  let view = { x: 0, y: 0, k: 1 };
  let fitted = false;
  let userMoved = false;   // 玩家手动平移或缩放过：之后不再自动复位
  let fitK = 1;            // 初次适配的缩放，用来判断"缩得很小"
  let placed: number[][] = [];   // 本帧已放下的计数器矩形，用来避让
  let hover: string | null = null;
  let selected: string | null = null;
  let size = { w: 0, h: 0, dpr: 1 };
  let pattern: CanvasPattern | null = null;
  let raf = 0;
  let drawAvg = 0;
  let bbox = { minX: 0, minY: 0, maxX: 1, maxY: 1 };
  let insetRight = 0;

  // ---- 命中盒（地图空间）：每帧由 drawDynamic 重新登记，鼠标悬停优先命中它们 ----
  /** 兵种棋子命中盒：一枚棋子 = 该区域同阵营聚合军团（units 为完整下辖列表）。 */
  interface UnitHit { unit: Unit; units: Unit[]; region: MapRegion; x: number; y: number; w: number; h: number; }
  /** 海区舰队 / 护航线船团命中盒。 */
  interface NavalHit {
    kind: 'convoy' | 'fleet';
    id: string; name: string;
    x: number; y: number; w: number; h: number;
    ships: number; threat: number; escorts: number; status: string;
  }
  let unitHitboxes: UnitHit[] = [];
  let navalHitboxes: NavalHit[] = [];
  let hoverUnit: UnitHit | null = null;
  let hoverNaval: NavalHit | null = null;
  /** 当前高亮的战区 id：该战区全部区域描金边。 */
  let theaterFocus: string | null = null;
  /** 后端下发的管辖地区优先于前缀推断：战区卡片点的是哪片地，就描哪片地。 */
  let theaterFocusIds: Set<string> | null = null;
  /** 等地图数据到位后再执行的管辖地区聚焦。 */
  let pendingRegionIds: string[] | null = null;
  /** 交火标徽命中盒（地图空间）：hover 弹战地态势浮卡，点击弹战地指挥卡。 */
  interface BattleHit { battle: ActiveBattle; id: string; x: number; y: number; w: number; h: number; }
  let battleHits: BattleHit[] = [];
  let hoverBattle: BattleHit | null = null;
  /** 情报余波命中盒（地图空间）：hover 看这条情报对这个战区做了什么。 */
  interface IntelHit { mark: IntelMark; x: number; y: number; w: number; h: number; }
  let intelHits: IntelHit[] = [];
  let hoverIntel: IntelHit | null = null;
  /**
   * 契约里的新海区 id（西部航道 / 北大西洋）在当前地图资产里还没有对应海区：
   * 先给一个大致方位，再推到最近的开阔海面，绝不让标徽落在陆地上。
   */
  const SEA_HINTS: Record<string, { cx: number; cy: number; zone: string }> = {
    sea_western_approaches: { cx: 862, cy: 934, zone: 'sea_atlantic_north' },
    sea_north_atlantic: { cx: 690, cy: 540, zone: 'sea_atlantic_north' },
  };
  /** 标徽外沿也要离岸：海战锚点留一圈净空。 */
  const SEA_ANCHOR_CLEARANCE = 26;
  /** 战场锚点：陆地区域 → 海区 → 方位提示（推到海面）。标徽一律画在安全内点上。 */
  /** approx：地图资产里还没有这个海区，锚点是推算出来的方位——定位只圈战场本身，不圈整片海区。 */
  interface Anchor { cx: number; cy: number; poly: number[][] | number[][][] | null; approx?: boolean; }
  const anchorCache = new Map<string, Anchor | null>();
  let anchorCacheData: MapData | null = null;
  function anchorOf(id: string): Anchor | null {
    if (!data || !id) return null;
    if (anchorCacheData !== data) {
      anchorCache.clear();
      anchorCacheData = data;
    }
    if (anchorCache.has(id)) return anchorCache.get(id) ?? null;
    const anchor = resolveAnchor(id);
    anchorCache.set(id, anchor);
    return anchor;
  }
  function resolveAnchor(id: string): Anchor | null {
    const d = data;
    if (!d) return null;
    const region = d.regions.find((r) => r.id === id);
    if (region) return { cx: region.cx, cy: region.cy, poly: region.poly };
    const zones = d.sea_zones ?? [];
    const zone = zones.find((z) => z.id === id);
    if (zone) {
      // 海区中心若贴着海岸（资产换版后可能出现），同样推到开阔海面
      const [cx, cy] = landRings.length && !isOpenSeaPoint(zone.cx, zone.cy, SEA_ANCHOR_CLEARANCE)
        ? pushToSea(zone.cx, zone.cy, SEA_ANCHOR_CLEARANCE)
        : [zone.cx, zone.cy];
      return { cx, cy, poly: zone.poly ?? null };
    }
    const hint = SEA_HINTS[id];
    if (!hint) return null;
    const [cx, cy] = landRings.length ? pushToSea(hint.cx, hint.cy, SEA_ANCHOR_CLEARANCE) : [hint.cx, hint.cy];
    const home = zones.find((z) => z.id === hint.zone)
      ?? zones.find((z) => ringsOf(z.poly ?? []).some((ring) => pointInPoly(cx, cy, ring)))
      ?? null;
    return { cx, cy, poly: home?.poly ?? null, approx: true };
  }
  let pendingTheaterFocus: string | null = null;
  let theaterFocusCb: ((theaterId: string | null) => void) | null = null;
  /** 战报 / 要务一键定位：飞到某个区域并亮一圈定位光圈。 */
  let pendingRegionFocus: string | null = null;
  let locate: { id: string; until: number } | null = null;
  /** 这一帧有没有画出需要持续呼吸 / 闪烁的标记（交火标徽、失守闪边、定位光圈）。 */
  let animating = false;
  let lastAnimAt = 0;

  function setTheaterFocus(theaterId: string | null, ids: string[] | null = null): void {
    const unchanged = theaterFocus === theaterId && !ids;
    theaterFocus = theaterId;
    theaterFocusIds = ids && ids.length ? new Set(ids) : null;
    if (unchanged) return;
    theaterFocusCb?.(theaterId);
    schedule();
  }

  function regionsOfTheater(theaterId: string): MapRegion[] {
    if (!data) return [];
    const regionIds = new Set<string>();
    const state = store.state;
    if (state) {
      for (const unit of state.war.units) {
        if (theaterOf(unit) === theaterId) regionIds.add(unit.region);
      }
    }
    for (const region of data.regions) {
      if (theaterOfRegion(region.id) === theaterId) regionIds.add(region.id);
    }
    return data.regions.filter((region) => regionIds.has(region.id));
  }

  /** 兵种 → 战区：后端给了 unit.theater 就用，否则按区域前缀推断。 */
  function theaterOf(u: Unit): string | null {
    if (u.theater) return u.theater;
    return theaterOfRegion(u.region ?? '');
  }

  /** 情报余波挂在战区的哪块地上：优先驻军最多的地区，没有驻军就取战区里最靠前的地区。 */
  function intelAnchor(theaterId: string): MapRegion | null {
    const regions = regionsOfTheater(theaterId);
    if (!regions.length) return null;
    const state = store.state;
    const count = new Map<string, number>();
    if (state) for (const u of state.war.units) count.set(u.region, (count.get(u.region) ?? 0) + 1);
    let best = regions[0], bestN = -1;
    for (const r of regions) {
      const n = count.get(r.id) ?? 0;
      if (n > bestN) { best = r; bestN = n; }
    }
    return best;
  }

  // ---- 尺寸 ----
  function resize(): void {
    const rect = stage.getBoundingClientRect();
    const dpr = Math.min(1.5, window.devicePixelRatio || 1);
    if (rect.width < 2 || rect.height < 2) return;
    const prev = size;
    size = { w: rect.width, h: rect.height, dpr };
    canvas.width = Math.round(rect.width * dpr);
    canvas.height = Math.round(rect.height * dpr);
    canvas.style.width = `${rect.width}px`;
    canvas.style.height = `${rect.height}px`;
    // 玩家没动过镜头时，窗口真的变宽变窄了才重新取景；只是高度变了（图例换行、危机条收放、抽屉开合）
    // 就盯住原来正中的那块地——切地图模式不该让镜头跳一下。
    if (data && !fitted) home();
    else if (data && !userMoved && Math.abs(size.w - prev.w) > 2) home();
    else if (data) keepCenter(prev);
    schedule();
  }

  /** 画布变大变小时，镜头盯住原来正中的那块地：窗口缩放、危机条收放都不该让地图跳一下。 */
  function keepCenter(prev: { w: number; h: number }): void {
    const dx = (size.w - prev.w) / 2, dy = (size.h - prev.h) / 2;
    if (!dx && !dy) return;
    view.x += dx;
    view.y += dy;
    clampView();
  }

  /** 主视图：不列颠与西欧前线——1940 年 5 月真正在打的那一片（不列颠、爱尔兰、法国北部与西部、低地国家、莱茵兰）。 */
  const HOME = ['uk_', 'eire', 'fr_north', 'fr_paris', 'fr_normandy', 'fr_brittany', 'be_', 'nl_', 'lu', 'de_west', 'de_north'];
  function home(): void {
    if (!data || size.w < 2) return;
    const W = data.meta.width, H = data.meta.height;
    const box = (pred: (id: string) => boolean): { minX: number; minY: number; maxX: number; maxY: number } | null => {
      let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
      for (const r of data!.regions) {
        if (!pred(r.id)) continue;
        for (const ring of ringsOf(r.poly)) {
          for (const [x, y] of ring) {
            if (!Number.isFinite(x) || !Number.isFinite(y)) continue;
            if (x < minX) minX = x;
            if (y < minY) minY = y;
            if (x > maxX) maxX = x;
            if (y > maxY) maxY = y;
          }
        }
      }
      return Number.isFinite(minX) ? { minX, minY, maxX, maxY } : null;
    };
    const all = box(() => true) ?? { minX: 0, minY: 0, maxX: W, maxY: H };
    bbox = all;
    const hb = box((id) => HOME.some((p) => id.startsWith(p))) ?? all;
    const pad = 24;
    const availW = Math.max(240, size.w - insetRight - pad * 2);
    const availH = Math.max(160, size.h - pad * 2);
    const hbW = Math.max(1, hb.maxX - hb.minX);
    const hbH = Math.max(1, hb.maxY - hb.minY);
    // 高度方向装下这条战线；画布比它宽就两侧多看一点（大西洋与波兰），不为了"整张图都看得见"把镜头拉远
    let k = Math.min(availH / hbH, (availW / hbW) * 1.2);
    k = Math.max(minK(), Math.min(6, k));
    view = {
      k,
      x: (size.w - insetRight) / 2 - ((hb.minX + hb.maxX) / 2) * k,
      y: size.h / 2 - ((hb.minY + hb.maxY) / 2) * k,
    };
    clampView();
    fitK = k;
    fitted = true;
    notifyView();
  }

  /** 聚焦到若干区域或海区（按 id 前缀匹配）。 */
  function focusOn(prefixes: string[]): void {
    if (!data || size.w < 2) return;
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    const grow = (x: number, y: number): void => {
      if (!Number.isFinite(x) || !Number.isFinite(y)) return;
      if (x < minX) minX = x;
      if (y < minY) minY = y;
      if (x > maxX) maxX = x;
      if (y > maxY) maxY = y;
    };
    for (const r of data.regions) {
      if (!prefixes.some((p) => r.id.startsWith(p))) continue;
      for (const ring of ringsOf(r.poly)) for (const [x, y] of ring) grow(x, y);
    }
    for (const z of data.sea_zones ?? []) {
      if (!prefixes.some((p) => z.id.startsWith(p))) continue;
      const rings = ringsOf(z.poly ?? []);
      if (rings.length) for (const ring of rings) for (const [x, y] of ring) grow(x, y);
      else grow(z.cx, z.cy);
    }
    if (!Number.isFinite(minX)) return;
    const pad = 48;
    const k = Math.max(minK(), Math.min(6, Math.min((size.w - pad * 2) / Math.max(1, maxX - minX), (size.h - pad * 2) / Math.max(1, maxY - minY))));
    view = { k, x: size.w / 2 - ((minX + maxX) / 2) * k, y: size.h / 2 - ((minY + maxY) / 2) * k };
    clampView();
    userMoved = true;
    schedule();
    notifyView();
  }

  /** 战区训令卡片点击：包络聚焦该战区全部区域，并给它们描金边。 */
  function focusTheater(theaterId: string): void {
    setTheaterFocus(theaterId);
    if (!data || size.w < 2) {
      pendingTheaterFocus = theaterId;
      return;
    }
    const regions = regionsOfTheater(theaterId);
    if (!regions.length) return;
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const region of regions) {
      for (const ring of ringsOf(region.poly)) {
        for (const [pointX, pointY] of ring) {
          if (!Number.isFinite(pointX) || !Number.isFinite(pointY)) continue;
          minX = Math.min(minX, pointX);
          minY = Math.min(minY, pointY);
          maxX = Math.max(maxX, pointX);
          maxY = Math.max(maxY, pointY);
        }
      }
    }
    if (!Number.isFinite(minX)) return;
    const pad = 56;
    const boxWidth = Math.max(1, maxX - minX);
    const boxHeight = Math.max(1, maxY - minY);
    const fit = Math.min((size.w - pad * 2) / boxWidth, (size.h - pad * 2) / boxHeight);
    const scale = Math.max(minK(), Math.min(3.4, fit));
    view = {
      k: scale,
      x: size.w / 2 - ((minX + maxX) / 2) * scale,
      y: size.h / 2 - ((minY + maxY) / 2) * scale,
    };
    clampView();
    userMoved = true;
    pendingTheaterFocus = null;
    schedule();
    notifyView();
  }

  /** 战报 / 要务一键定位：包络聚焦单个区域，描金边并亮一圈定位光圈。 */
  function focusRegion(regionId: string): void {
    if (!regionId) return;
    setTheaterFocus(null);
    selected = regionId;
    locate = { id: regionId, until: performance.now() + 2600 };
    if (!data || size.w < 2) {
      pendingRegionFocus = regionId;
      schedule();
      return;
    }
    const anchor = anchorOf(regionId);
    if (!anchor) return;
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    for (const ring of anchor.approx ? [] : ringsOf(anchor.poly ?? [])) {
      for (const [pointX, pointY] of ring) {
        if (!Number.isFinite(pointX) || !Number.isFinite(pointY)) continue;
        minX = Math.min(minX, pointX);
        minY = Math.min(minY, pointY);
        maxX = Math.max(maxX, pointX);
        maxY = Math.max(maxY, pointY);
      }
    }
    // 方位锚点（契约新海区）或没有多边形的海区：按一个点撑开一个可见的框，镜头对准战场本身
    if (!Number.isFinite(minX)) {
      minX = anchor.cx - 90;
      maxX = anchor.cx + 90;
      minY = anchor.cy - 90;
      maxY = anchor.cy + 90;
    }
    const pad = 96;
    const boxWidth = Math.max(1, maxX - minX);
    const boxHeight = Math.max(1, maxY - minY);
    const fit = Math.min((size.w - pad * 2) / boxWidth, (size.h - pad * 2) / boxHeight);
    const scale = Math.max(minK(), Math.min(3.6, fit));
    view = {
      k: scale,
      x: size.w / 2 - ((minX + maxX) / 2) * scale,
      y: size.h / 2 - ((minY + maxY) / 2) * scale,
    };
    clampView();
    userMoved = true;
    pendingRegionFocus = null;
    schedule();
    notifyView();
  }

  /** 战区卡片点击：按后端下发的管辖地区包络聚焦并描金边（海区与近似锚点也算）。 */
  function focusRegions(regionIds: string[], theaterId: string | null = null): void {
    const ids = regionIds.filter((id) => !!id);
    if (!ids.length) {
      if (theaterId) focusTheater(theaterId);
      return;
    }
    if (!data || size.w < 2) {
      pendingRegionIds = ids;
      pendingTheaterFocus = theaterId;
      return;
    }
    let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
    const grow = (x: number, y: number): void => {
      if (!Number.isFinite(x) || !Number.isFinite(y)) return;
      if (x < minX) minX = x;
      if (y < minY) minY = y;
      if (x > maxX) maxX = x;
      if (y > maxY) maxY = y;
    };
    for (const id of ids) {
      const anchor = anchorOf(id);
      if (!anchor) continue;
      const rings = ringsOf(anchor.poly ?? []);
      if (rings.length) for (const ring of rings) for (const [x, y] of ring) grow(x, y);
      else { grow(anchor.cx - 90, anchor.cy - 90); grow(anchor.cx + 90, anchor.cy + 90); }
    }
    if (!Number.isFinite(minX)) {
      if (theaterId) focusTheater(theaterId);
      return;
    }
    setTheaterFocus(theaterId, ids);
    const pad = 56;
    const boxWidth = Math.max(1, maxX - minX);
    const boxHeight = Math.max(1, maxY - minY);
    const fit = Math.min((size.w - pad * 2) / boxWidth, (size.h - pad * 2) / boxHeight);
    const scale = Math.max(minK(), Math.min(3.4, fit));
    view = {
      k: scale,
      x: size.w / 2 - ((minX + maxX) / 2) * scale,
      y: size.h / 2 - ((minY + maxY) / 2) * scale,
    };
    clampView();
    userMoved = true;
    pendingRegionIds = null;
    pendingTheaterFocus = null;
    schedule();
    notifyView();
  }

  function panBy(dx: number, dy: number): void {
    view.x += dx;
    view.y += dy;
    clampView();
    userMoved = true;
    schedule();
  }

  /** 最小缩放：整张图（含苏联纵深与大西洋）要能缩进视口。 */
  function minK(): number {
    if (!data) return 0.2;
    const fit = Math.min(size.w / data.meta.width, size.h / data.meta.height);
    return Math.max(0.12, fit * 0.9);
  }

  /** 别把地图整个拖出画面：四周至少留一截地图边。 */
  function clampView(): void {
    if (!data || size.w < 2) return;
    const keep = 140;
    const minX = size.w - data.meta.width * view.k - keep;
    const maxX = keep;
    const minY = size.h - data.meta.height * view.k - keep;
    const maxY = keep;
    if (minX <= maxX) view.x = Math.max(minX, Math.min(maxX, view.x));
    if (minY <= maxY) view.y = Math.max(minY, Math.min(maxY, view.y));
  }

  function schedule(): void {
    if (raf) return;
    raf = requestAnimationFrame(() => {
      raf = 0;
      draw();
    });
  }

  const toMap = (cx: number, cy: number): [number, number] => [(cx - view.x) / view.k, (cy - view.y) / view.k];

  // ---- 绘制 ----
  /** 静态层：底图、边界、区域名、标签——画进离屏缓存，平移时整张贴过去。 */
  function drawStatic(g: CanvasRenderingContext2D): void {
    if (!data || size.w < 2) return;
    // 注意：不要在这里 setTransform——调用方（renderCache）已经设好了"视口 + 边距"的变换
    const useBase = !!baseImg && !synthetic;

    const k = view.k;
    const px = 1 / k; // 1 屏幕像素对应的地图长度
    const s = store.state;
    const idx = s ? indexWar(s) : null;
    const live = new Map<string, Region>();
    if (s) for (const r of s.war.regions) live.set(r.id, r);
    const ctrlOf = (id: string, fallback: string): string => live.get(id)?.controller ?? fallback;
    // 兵力：按区域统计我方 / 敌方师数当量
    const force = new Map<string, { ours: number; theirs: number }>();
    if (idx) {
      for (const [rid, list] of idx.units) {
        let ours = 0, theirs = 0;
        for (const u of list) {
          if (ALLIED.has(u.owner)) ours += u.strength;
          else if (AXIS.has(u.owner)) theirs += u.strength;
        }
        force.set(rid, { ours, theirs });
      }
    }
    const fillOf = (r: MapRegion): string => {
      if (mapMode === 'supply') return supplyColor(live.get(r.id)?.supply ?? 1);
      if (mapMode === 'force') {
        const f = force.get(r.id);
        if (!f || (f.ours + f.theirs) < 0.01) return 'rgb(150,144,128)';
        return forceColor(f.ours / (f.ours + f.theirs));
      }
      return colorOf(ctrlOf(r.id, r.controller));
    };



    // 地形底图：真实晕渲，按地图空间绘制（随平移缩放）
    if (useBase && baseImg) {
      g.imageSmoothingEnabled = true;
      g.imageSmoothingQuality = 'high';
      g.drawImage(baseImg, 0, 0, data.meta.width, data.meta.height);
    }

    // 经纬网（很淡，像海图）
    g.strokeStyle = useBase ? 'rgba(239,230,210,0.075)' : 'rgba(26,23,20,0.1)';
    g.lineWidth = px;
    g.setLineDash([6 * px, 6 * px]);
    {
      const x0 = Math.floor(((-MARGIN - view.x) / k) / 200) * 200 - 200, x1 = (size.w + MARGIN - view.x) / k + 200;
      const y0 = Math.floor(((-MARGIN - view.y) / k) / 200) * 200 - 200, y1 = (size.h + MARGIN - view.y) / k + 200;
      for (let x = x0; x <= x1; x += 200) {
        g.beginPath(); g.moveTo(x, y0); g.lineTo(x, y1); g.stroke();
      }
      for (let y = y0; y <= y1; y += 200) {
        g.beginPath(); g.moveTo(x0, y); g.lineTo(x1, y); g.stroke();
      }
    }
    g.setLineDash([]);

    // 海浪细纹（只在没有底图时画）
    if (!useBase) {
      g.strokeStyle = 'rgba(26,23,20,0.07)';
      g.lineWidth = px;
      for (let y = 20; y < data.meta.height; y += 46) {
        g.beginPath();
        for (let x = 0; x <= data.meta.width; x += 80) {
          const yy = y + Math.sin(x * 0.011 + y * 0.07) * 7;
          if (x === 0) g.moveTo(x, yy);
          else g.quadraticCurveTo(x - 40, yy + 5, x, yy);
        }
        g.stroke();
      }
    }

    // 海区：底图上只描一圈淡线
    for (const z of data.sea_zones ?? []) {
      const pz = inkPath2D(z.poly, 3, z.cx);
      if (!useBase) { g.fillStyle = 'rgba(70,96,112,0.045)'; g.fill(pz); }
      g.strokeStyle = useBase ? 'rgba(239,230,210,0.13)' : 'rgba(26,23,20,0.08)';
      g.lineWidth = px * 0.9;
      g.stroke(pz);
    }

    // 政治底色：叠在地形上（overlay 保留地形明暗），再薄薄洗一层纯色把色相拉正
    g.globalCompositeOperation = useBase ? 'overlay' : 'source-over';
    for (const r of data.regions) {
      g.fillStyle = fillOf(r);
      g.globalAlpha = useBase ? 0.6 : 0.86;
      g.fill(plainPath2D(r.poly));
    }
    g.globalCompositeOperation = 'source-over';
    if (useBase) {
      for (const r of data.regions) {
        g.fillStyle = fillOf(r);
        g.globalAlpha = 0.22;
        g.fill(plainPath2D(r.poly));
      }
      g.globalAlpha = 1;
    } else {
      // 纸纹罩一层（合成图回退）
      g.globalCompositeOperation = 'multiply';
      g.fillStyle = pattern ?? PAPER;
      g.globalAlpha = 0.32;
      for (const r of data.regions) g.fill(inkPath2D(r.poly, 2.5, r.cx + r.cy));
      g.globalAlpha = 1;
      g.globalCompositeOperation = 'source-over';
    }

    // 边界：省界很淡，国界清楚（一次描完一条路径，重叠处不会叠深）
    g.lineJoin = 'round';
    g.lineCap = 'round';
    g.strokeStyle = useBase ? 'rgba(18,16,13,0.26)' : 'rgba(26,23,20,0.72)';
    g.lineWidth = px * 1;
    g.beginPath();
    for (const r of data.regions) {
      const p = plainPath2D(r.poly);
      g.stroke(p);
    }
    if (useBase) {
      g.strokeStyle = 'rgba(14,12,10,0.82)';
      g.lineWidth = px * 2.1;
      g.beginPath();
      for (const e of shared) {
        const ca = ctrlOf(e.a, data.regions.find((r) => r.id === e.a)?.controller ?? '');
        const cb = ctrlOf(e.b, data.regions.find((r) => r.id === e.b)?.controller ?? '');
        if (ca === cb) continue;
        for (const [p, q] of e.segs) { g.moveTo(p[0], p[1]); g.lineTo(q[0], q[1]); }
      }
      g.stroke();
    }

    // front=true：红铅笔战线（先宽而淡做光晕，再细而实）
    for (const r of data.regions) {
      const lr = live.get(r.id);
      if (!(lr?.front ?? false)) continue;
      const pf = plainPath2D(r.poly);
      g.fillStyle = 'rgba(190,40,30,0.16)';
      g.fill(pf);
      g.lineJoin = 'round';
      g.strokeStyle = 'rgba(190,40,30,0.28)';
      g.lineWidth = px * 6;
      g.stroke(pf);
      g.strokeStyle = 'rgba(214,58,44,0.95)';
      g.lineWidth = px * 2.2;
      g.stroke(pf);
    }

    // 区域名（小字，浅色 + 深色描边）
    g.textAlign = 'center';
    g.textBaseline = 'middle';
    g.lineJoin = 'round';
    if (k >= fitK * 1.15) {
      const a = Math.min(0.95, (k / fitK - 1.15) * 3 + 0.5);
      for (const r of data.regions) {
        g.font = `${Math.max(10, 12.5 * px)}px ${KAI}`;
        g.lineWidth = px * 3;
        g.strokeStyle = `rgba(14,12,10,${(a * 0.62).toFixed(2)})`;
        g.strokeText(r.name, r.cx, r.cy - 30 * px);
        g.fillStyle = `rgba(239,230,210,${a.toFixed(2)})`;
        g.fillText(r.name, r.cx, r.cy - 30 * px);
      }
    }

    // 战线箭头（只在真正交火时画；没有驻军的边界不算战线）
    if (s) {
      for (const f of s.war.fronts) {
        if (!f.active) continue;
        const a = data.regions.find((r) => r.id === f.a);
        const b = data.regions.find((r) => r.id === f.b);
        if (!a || !b) continue;
        drawArrow(g, a.cx, a.cy, b.cx, b.cy, f.attacker === 'GBR' ? '#1f3a2e' : RED, px, 1);
      }
    }

    // 航线细绳
    if (s) for (const c of s.war.naval.convoys) drawConvoy(g, c, px);

    // 城市图钉
    // 海区名（淡蓝灰小字，斜体）
    g.textAlign = 'center';
    g.textBaseline = 'middle';
    g.font = `italic ${Math.max(9, 11.5 * px)}px ${KAI}`;
    for (const z of data.sea_zones ?? []) {
      if (z.cx < bbox.minX || z.cx > bbox.maxX || z.cy < bbox.minY || z.cy > bbox.maxY) continue;
      g.lineWidth = px * 2.5;
      g.strokeStyle = 'rgba(10,14,18,0.45)';
      g.strokeText(z.name, z.cx, z.cy);
      g.fillStyle = 'rgba(196,214,222,0.62)';
      g.fillText(z.name, z.cx, z.cy);
    }

    for (const c of data.cities) drawPin(g, c.x, c.y, c.kind === 'capital', px);

    // 国家标签
    for (const l of data.labels) {
      g.save();
      g.translate(l.x, l.y);
      g.rotate((l.angle * Math.PI) / 180);
      const zk = Math.max(0.7, Math.min(1.3, view.k / fitK));
      const fs = Math.max(17, Math.min(26, l.size * 0.55)) * px * zk;
      g.font = `700 ${fs}px ${KAI}`;
      g.lineJoin = 'round';
      g.lineWidth = fs * 0.16;
      g.strokeStyle = 'rgba(12,10,8,0.5)';
      const gap = fs * 0.5;
      const chars = [...l.text];
      const total = chars.reduce((n, ch) => n + g.measureText(ch).width, 0) + gap * (chars.length - 1);
      let x = -total / 2;
      g.textAlign = 'left';
      for (const ch of chars) {
        const wch = g.measureText(ch).width;
        g.strokeText(ch, x, 0);
        g.fillStyle = 'rgba(244,236,214,0.86)';
        g.fillText(ch, x, 0);
        x += wch + gap;
      }
      g.restore();
    }

  }

  /** 动态层：悬停高亮、战区高亮、舰队、兵牌、战斗气泡——每帧重画（它们随战局变，缓存里放不住）。 */
  function drawDynamic(g: CanvasRenderingContext2D): void {
    if (!data) return;
    const k = view.k;
    const px = 1 / k;
    const s = store.state;
    const idx = s ? indexWar(s) : null;
    animating = false;
    const reduced = document.documentElement.dataset.motion === 'reduced';
    const clock = reduced ? 0.5 : performance.now() / 1000;
    const bulletin = s ? bulletinOf(s) : null;
    const changes = s ? recentTerritoryChanges(s) : [];
    // 命中盒每帧重新登记：交火标徽 > 兵种棋子 > 舰队 > 情报旗 > 区域
    unitHitboxes = [];
    navalHitboxes = [];
    battleHits = [];
    intelHits = [];
    g.save();
    g.translate(view.x, view.y);
    g.scale(k, k);
    // 悬停 / 选中
    for (const r of data.regions) {
      if (r.id !== hover && r.id !== selected) continue;
      const ph = plainPath2D(r.poly);
      g.fillStyle = r.id === selected ? 'rgba(255,244,214,0.26)' : 'rgba(255,244,214,0.14)';
      g.fill(ph);
      g.strokeStyle = r.id === selected ? '#f0c96a' : 'rgba(240,201,106,0.75)';
      g.lineWidth = px * (r.id === selected ? 3 : 2);
      g.stroke(ph);
    }

    // V4 战况标注（底下一层）：近 3 天失守 = 描红闪边，光复 = 描金闪边
    for (const c of changes) {
      const r = data.regions.find((x) => x.id === c.region_id);
      if (!r) continue;
      const ph = plainPath2D(r.poly);
      const flash = reduced ? 0.72 : 0.42 + 0.58 * Math.abs(Math.sin(clock * 2.2));
      g.save();
      g.strokeStyle = c.fell ? `rgba(196,40,28,${(0.32 * flash).toFixed(3)})` : `rgba(232,184,64,${(0.32 * flash).toFixed(3)})`;
      g.lineWidth = px * 8;
      g.stroke(ph);
      g.strokeStyle = c.fell ? `rgba(196,40,28,${flash.toFixed(3)})` : `rgba(232,184,64,${flash.toFixed(3)})`;
      g.lineWidth = px * 3;
      g.stroke(ph);
      g.restore();
      animating = true;
    }

    // 战区高亮：按后端下发的管辖地区描金边——陆地、海区、方位锚点一视同仁，
    // 大西洋战区整片都是海区，点了不能没反应。
    if (theaterFocus) {
      const focusedIds = theaterFocusIds ?? new Set(regionsOfTheater(theaterFocus).map((region) => region.id));
      g.save();
      g.setLineDash([px * 9, px * 6]);
      g.fillStyle = 'rgba(240,201,106,0.14)';
      g.strokeStyle = 'rgba(240,201,106,0.9)';
      g.lineWidth = px * 2.6;
      for (const id of focusedIds) {
        const anchor = anchorOf(id);
        if (!anchor) continue;
        const poly = anchor.poly;
        if (poly && ringsOf(poly).length) {
          const ph = plainPath2D(poly);
          g.fill(ph);
          g.stroke(ph);
        } else {
          g.beginPath();
          g.arc(anchor.cx, anchor.cy, px * 34, 0, Math.PI * 2);
          g.fill();
          g.stroke();
        }
      }
      g.restore();
    }

    // 舰队与船团（登记海区命中盒）
    drawFleets(g, px);

    // 兵种棋子：牌面跟着缩放走；缩到主视图的七成以下就退化成小牌（只留国旗色条与一个色点），
    // 数字与状态条去悬停信息卡里看——那一档再画数字只会糊成一片。再小就只画前线与成建制的驻军。
    placed = [];
    if (idx) {
      const rel = fitK ? view.k / fitK : 1;
      const chips = rel < 0.72;
      const isFront = (id: string): boolean => !!idx.region.get(id)?.front;
      const order = [...data.regions].sort((a, b) => (isFront(b.id) ? 1 : 0) - (isFront(a.id) ? 1 : 0));
      for (const r of order) {
        const list = idx.units.get(r.id);
        if (!list || !list.length) continue;
        if (chips && rel < 0.45 && !isFront(r.id) && list.length < 2) continue;
        drawCounters(g, r, list, px, chips ? 0.42 : Math.max(0.72, Math.min(1, rel)), chips);
      }
    }

    // 战斗气泡：正在交火的战线中点画一个圆点（绿 = 我方占优，红 = 敌方占优），里面是推进度
    if (s) {
      for (const f of s.war.fronts) {
        if (!f.active) continue;
        const a = data.regions.find((r) => r.id === f.a);
        const b = data.regions.find((r) => r.id === f.b);
        if (!a || !b) continue;
        // 气泡偏离连线一点，避免压在两端的部队计数器上
        const dx = b.cx - a.cx, dy = b.cy - a.cy;
        const dl = Math.hypot(dx, dy) || 1;
        const mx = (a.cx + b.cx) / 2 - (dy / dl) * px * 20;
        const my = (a.cy + b.cy) / 2 + (dx / dl) * px * 20;
        const ours = ALLIED.has(f.attacker);
        const good = ours ? f.progress >= 0.5 : f.progress < 0.5;
        const rad = px * (view.k < fitK * 0.72 ? 9 : 13);
        g.beginPath();
        g.arc(mx, my, rad, 0, Math.PI * 2);
        g.fillStyle = good ? 'rgba(52,104,68,0.94)' : 'rgba(168,40,30,0.94)';
        g.fill();
        g.lineWidth = px * 1.6;
        g.strokeStyle = 'rgba(244,236,214,0.9)';
        g.stroke();
        if (view.k >= fitK * 0.72) {
          g.font = `700 ${Math.max(11 * px, Math.min(9, 16 * px))}px ${SANS}`;   // 屏幕字高锁在 11–16px：放大到 600% 也不撑成巨字
          g.textAlign = 'center';
          g.textBaseline = 'middle';
          g.fillStyle = 'rgba(250,244,228,0.98)';
          g.fillText(`${Math.round(f.progress * 100)}`, mx, my + px * 0.5);
        }
      }
    }

    // V4 战况标注（最上面一层）：失守 / 光复小旗 + 正在激战的交火标徽
    for (const c of changes) {
      const r = data.regions.find((x) => x.id === c.region_id);
      if (!r) continue;
      const bb = boundsOfRegion(r);
      if (!bb) continue;
      const label = c.fell ? '失守' : '光复';
      g.font = `700 ${Math.max(11 * px, Math.min(9, 16 * px))}px ${SANS}`;   // 屏幕字高锁在 11–16px：放大到 600% 也不撑成巨字
      const lw = g.measureText(label).width + px * 10;
      const lh = px * 15;
      const lx = (bb.x0 + bb.x1) / 2 - lw / 2;
      const ly = bb.y0 - lh * 0.55;
      rr(g, lx, ly, lw, lh, px * 3);
      g.fillStyle = c.fell ? 'rgba(163,34,26,0.95)' : 'rgba(176,141,62,0.97)';
      g.fill();
      g.lineWidth = px;
      g.strokeStyle = 'rgba(250,244,228,0.85)';
      g.stroke();
      g.fillStyle = 'rgba(250,244,228,0.98)';
      g.textAlign = 'center';
      g.textBaseline = 'middle';
      g.fillText(label, lx + lw / 2, ly + lh / 2 + px * 0.5);
    }

    // 交火标徽：画在区域安全内点（r.cx / r.cy），按陆 / 海 / 空画不同军标，
    // 下面压一条红绿战力推拉条——一眼就能看出哪里在打、谁占上风。
    for (const x of bulletin?.active_battles ?? []) {
      const anchor = anchorOf(x.region_id);
      if (!anchor) continue;
      const intensity = Math.max(0.2, Math.min(1, x.intensity ?? 0.6));
      const pulse = reduced ? 0.5 : 0.5 + 0.5 * Math.sin(clock * 3.0);
      const small = view.k < fitK * 0.72;
      const rad = px * (small ? 9 : 13);
      const bx = anchor.cx;
      const by = anchor.cy;
      const hovered = hoverBattle?.id === battleIdOf(x);
      const kind: BattleKind = x.kind === 'sea' || x.kind === 'air' ? x.kind : 'land';
      // 呼吸光晕：越激烈越亮；鼠标压上来再放大一圈
      g.beginPath();
      g.arc(bx, by, rad * (1.3 + 0.85 * pulse) * (hovered ? 1.18 : 1), 0, Math.PI * 2);
      g.fillStyle = `rgba(196,40,28,${(0.16 + 0.26 * pulse * intensity).toFixed(3)})`;
      g.fill();
      // 标徽本体：陆战红盾 / 海战深红圆 / 空战暗红圆
      g.save();
      if (kind === 'land') {
        g.beginPath();
        g.moveTo(bx - rad, by - rad * 0.82);
        g.lineTo(bx + rad, by - rad * 0.82);
        g.lineTo(bx + rad, by + rad * 0.12);
        g.quadraticCurveTo(bx + rad * 0.92, by + rad * 0.86, bx, by + rad * 1.12);
        g.quadraticCurveTo(bx - rad * 0.92, by + rad * 0.86, bx - rad, by + rad * 0.12);
        g.closePath();
      } else {
        g.beginPath();
        g.arc(bx, by, rad, 0, Math.PI * 2);
      }
      g.fillStyle = kind === 'sea' ? 'rgba(120,26,20,0.97)' : kind === 'air' ? 'rgba(150,40,26,0.97)' : 'rgba(163,34,26,0.97)';
      g.fill();
      g.lineWidth = px * (hovered ? 2.4 : 1.6);
      g.strokeStyle = hovered ? 'rgba(255,226,150,0.98)' : 'rgba(250,244,228,0.94)';
      g.stroke();
      g.lineCap = 'round';
      g.lineJoin = 'round';
      g.lineWidth = px * 1.8;
      g.strokeStyle = 'rgba(250,244,228,0.98)';
      g.beginPath();
      if (kind === 'land') {
        // 交叉双剑
        const q = rad * 0.46;
        g.moveTo(bx - q, by - q * 0.8);
        g.lineTo(bx + q, by + q);
        g.moveTo(bx + q, by - q * 0.8);
        g.lineTo(bx - q, by + q);
      } else if (kind === 'sea') {
        // 铁锚：锚环 + 锚杆 + 锚爪
        const q = rad * 0.5;
        g.moveTo(bx, by - q);
        g.lineTo(bx, by + q * 0.9);
        g.moveTo(bx - q * 0.55, by - q * 0.42);
        g.lineTo(bx + q * 0.55, by - q * 0.42);
        g.moveTo(bx - q * 0.86, by + q * 0.32);
        g.quadraticCurveTo(bx, by + q * 1.5, bx + q * 0.86, by + q * 0.32);
      } else {
        // 防空十字 + 战机箭头
        const q = rad * 0.52;
        g.moveTo(bx - q, by);
        g.lineTo(bx + q, by);
        g.moveTo(bx, by - q);
        g.lineTo(bx, by + q);
        g.moveTo(bx - q * 0.62, by + q * 0.62);
        g.lineTo(bx, by - q * 0.2);
        g.lineTo(bx + q * 0.62, by + q * 0.62);
      }
      g.stroke();
      g.restore();
      // 战力推拉条：红 = 敌军占的地，绿 = 我军占的地
      const progress = battleProgressOf(x);
      const bw = rad * 2.5;
      const bh = Math.max(px * 4, rad * 0.3);
      const bxx = bx - bw / 2;
      const byy = by + rad * 1.38;
      rr(g, bxx, byy, bw, bh, bh / 2);
      g.fillStyle = 'rgba(163,34,26,0.96)';
      g.fill();
      g.save();
      g.beginPath();
      g.rect(bxx, byy, (bw * progress) / 100, bh);
      g.clip();
      rr(g, bxx, byy, bw, bh, bh / 2);
      g.fillStyle = 'rgba(61,107,70,0.98)';
      g.fill();
      g.restore();
      g.lineWidth = px * 1;
      g.strokeStyle = 'rgba(250,244,228,0.9)';
      rr(g, bxx, byy, bw, bh, bh / 2);
      g.stroke();
      // 中线：我军占一半的刻度
      g.beginPath();
      g.moveTo(bx, byy - px);
      g.lineTo(bx, byy + bh + px);
      g.strokeStyle = 'rgba(250,244,228,0.75)';
      g.stroke();
      battleHits.push({ battle: x, id: battleIdOf(x), x: bx - rad * 1.4, y: by - rad * 1.4, w: rad * 2.8, h: rad * 2.8 + bh + px * 4 });
      animating = true;
    }

    // 情报余波：采信对了的战区挂绿旗，采信错了或错过的挂红旗。情报不是一次性的加减分，
    // 它会在那个战区挂上十几天——地图上看得见，悬停看它做了什么。
    for (const m of intelMarksOf(s?.intel) ?? []) {
      const region = intelAnchor(m.theater_id);
      if (!region) continue;
      const small = view.k < fitK * 0.72;
      const w = px * (small ? 17 : 21), h = px * (small ? 15 : 18);
      const bx = region.cx - w / 2;
      const by = region.cy - px * (small ? 30 : 38);
      rr(g, bx, by, w, h, px * 3);
      g.fillStyle = m.good === false ? 'rgba(163,34,26,0.96)' : 'rgba(46,96,62,0.96)';
      g.fill();
      g.lineWidth = px * 1.2;
      g.strokeStyle = 'rgba(250,244,228,0.92)';
      g.stroke();
      g.font = `700 ${Math.max(11 * px, Math.min(9, 13 * px))}px ${SANS}`;
      g.textAlign = 'center';
      g.textBaseline = 'middle';
      g.fillStyle = 'rgba(250,244,228,0.98)';
      g.fillText('情', bx + w / 2, by + h / 2 + px * 0.5);
      intelHits.push({ mark: m, x: bx - px * 2, y: by - px * 2, w: w + px * 4, h: h + px * 4 });
    }

    // 一键定位光圈：战报 / 要务点「地图定位」后，这个区域会亮两秒半（海战锚点画扩散光圈）
    if (locate) {
      const now = performance.now();
      if (now < locate.until) {
        const anchor = anchorOf(locate.id);
        if (anchor) {
          const t = 1 - (locate.until - now) / 2600;
          g.save();
          g.fillStyle = `rgba(255,214,110,${(0.3 * (1 - t)).toFixed(3)})`;
          g.strokeStyle = `rgba(255,214,110,${(0.92 * (1 - t)).toFixed(3)})`;
          g.lineWidth = px * (10 + 26 * t);
          const poly = anchor.approx ? null : anchor.poly;
          if (poly && ringsOf(poly).length) {
            const ph = plainPath2D(poly);
            g.fill(ph);
            g.stroke(ph);
          } else {
            g.beginPath();
            g.arc(anchor.cx, anchor.cy, px * (34 + 46 * t), 0, Math.PI * 2);
            g.fill();
            g.stroke();
          }
          g.restore();
          animating = true;
        }
      } else {
        locate = null;
      }
    }

    g.restore();
  }

  // ---- 静态层缓存 ----
  // 底图、边界、区域名每帧都一样：画进一张比视口大一圈的离屏画布，平移时整张贴过去。
  // 只有走出缓存范围、缩放变了、战局变了，或者停手之后，才重画一次。
  const MARGIN = 420;
  const cache = document.createElement('canvas');
  const cctx = cache.getContext('2d');
  let cacheRect = { x0: 0, y0: 0, x1: 0, y1: 0, k: 0 };
  let cacheSig = '';
  let interactUntil = 0;
  let idleTimer = 0;
  let staticRev = '';
  let cacheRenders = 0;

  /** 交互中（拖动 / 滚轮）先不重画缓存：把旧的那张拉伸顶着，停手 180ms 后再画清晰的一张。 */
  function markInteract(): void {
    interactUntil = performance.now() + 180;
    if (idleTimer) clearTimeout(idleTimer);
    idleTimer = window.setTimeout(() => { interactUntil = 0; cacheSig = ''; schedule(); }, 200);
  }

  function renderCache(sig: string): void {
    if (!cctx || !data) return;
    const { w, h, dpr } = size;
    const cw = w + MARGIN * 2, ch = h + MARGIN * 2;
    const pw = Math.round(cw * dpr), ph = Math.round(ch * dpr);
    if (cache.width !== pw || cache.height !== ph) { cache.width = pw; cache.height = ph; }
    cctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    cctx.clearRect(0, 0, cw, ch);
    // 纸 + 海面水洗：屏幕空间铺满整张缓存。地图范围之外也要有底，不然拖出地图边缘会露出上一帧的残影
    if (!pattern) pattern = paperPattern(cctx);
    // 地图范围之外铺深海色（与底图的海面衔接），再叠一层很淡的纸纹：拖出地图边缘不会露出米色空白
    cctx.fillStyle = '#263e4e';
    cctx.fillRect(0, 0, cw, ch);
    cctx.fillStyle = pattern ?? PAPER;
    cctx.globalAlpha = 0.1;
    cctx.fillRect(0, 0, cw, ch);
    cctx.globalAlpha = 1;
    cctx.save();
    cctx.translate(view.x + MARGIN, view.y + MARGIN);
    cctx.scale(view.k, view.k);
    drawStatic(cctx);
    cctx.restore();
    cacheRect = {
      x0: (-MARGIN - view.x) / view.k,
      y0: (-MARGIN - view.y) / view.k,
      x1: (w + MARGIN - view.x) / view.k,
      y1: (h + MARGIN - view.y) / view.k,
      k: view.k,
    };
    cacheSig = sig;
    cacheRenders++;
    stage.dataset.cacheRenders = String(cacheRenders);
  }

  function draw(): void {
    if (!ctx || !data || size.w < 2) return;
    const t0 = performance.now();
    const { w, h, dpr } = size;
    const st = store.state;
    const sig = `${staticRev}|${mapMode}|${w}x${h}|${fitK.toFixed(3)}|${st ? st.rev : 0}`;
    const vx0 = -view.x / view.k, vy0 = -view.y / view.k;
    const vx1 = (w - view.x) / view.k, vy1 = (h - view.y) / view.k;
    const exact = cacheSig === sig && cacheRect.k === view.k &&
      vx0 >= cacheRect.x0 - 0.5 && vy0 >= cacheRect.y0 - 0.5 && vx1 <= cacheRect.x1 + 0.5 && vy1 <= cacheRect.y1 + 0.5;
    const interacting = performance.now() < interactUntil;
    const overlap = vx1 > cacheRect.x0 && vx0 < cacheRect.x1 && vy1 > cacheRect.y0 && vy0 < cacheRect.y1;
    // 交互中且旧缓存还能覆盖，就先拉伸顶着；否则重画
    const tSeg0 = performance.now();
    if (!exact && !(interacting && overlap && cacheSig === sig)) renderCache(sig);
    const tSeg1 = performance.now();

    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    if (!exact) {
      // 缓存没铺满视口（交互中拉伸着贴）时先铺一层纸底，避免露出上一帧的残影
      ctx.fillStyle = PAPER;
      ctx.fillRect(0, 0, w, h);
    }
    // 1:1 贴图不需要插值：关掉平滑就是一次整块拷贝，比高质量滤波快一个量级
    ctx.imageSmoothingEnabled = !exact;
    ctx.imageSmoothingQuality = 'low';
    const ck = cacheRect.k || view.k;
    const sx = Math.max(0, (vx0 - cacheRect.x0) * ck * dpr);
    const sy = Math.max(0, (vy0 - cacheRect.y0) * ck * dpr);
    const sw = Math.min(cache.width - sx, (vx1 - vx0) * ck * dpr);
    const sh = Math.min(cache.height - sy, (vy1 - vy0) * ck * dpr);
    if (sw > 1 && sh > 1) {
      const dx = (cacheRect.x0 + sx / (ck * dpr) - vx0) * view.k;
      const dy = (cacheRect.y0 + sy / (ck * dpr) - vy0) * view.k;
      ctx.drawImage(cache, sx, sy, sw, sh, dx, dy, (sw / (ck * dpr)) * view.k, (sh / (ck * dpr)) * view.k);
    }
    const tSeg2 = performance.now();
    drawDynamic(ctx);
    const tSeg3 = performance.now();
    const segW = window as unknown as { __mapSeg?: Record<string, number> };
    if (segW.__mapSeg) {
      segW.__mapSeg.cache = (segW.__mapSeg.cache ?? 0) + (tSeg1 - tSeg0);
      segW.__mapSeg.blit = (segW.__mapSeg.blit ?? 0) + (tSeg2 - tSeg1);
      segW.__mapSeg.dyn = (segW.__mapSeg.dyn ?? 0) + (tSeg3 - tSeg2);
      segW.__mapSeg.total = (segW.__mapSeg.total ?? 0) + (performance.now() - t0);
      segW.__mapSeg.n = (segW.__mapSeg.n ?? 0) + 1;
    }

    // 屏幕空间：罗盘 + 比例尺
    drawCompass(ctx, w - 62, h - 96, 34);
    drawScale(ctx, w - 150, h - 14, view.k);
    // 性能探针：滚动平均写在 data-draw-ms 上，自动化脚本可读
    const ms = performance.now() - t0;
    drawAvg = drawAvg * 0.9 + ms * 0.1;
    stage.dataset.drawMs = drawAvg.toFixed(2);
    // 交火标徽的呼吸脉冲 / 失守闪边 / 定位光圈需要持续重绘：约 30 帧，够柔和也不烧机器。
    // data-motion="reduced" 时 animating 恒为 false，只画静帧。
    // 地图被切走（房间隐藏）时不再为呼吸脉冲重绘：看不见的画布每帧重画只是白烧 CPU
    if (animating && stage.getClientRects().length > 0 && ms - lastAnimAt > 32) {
      lastAnimAt = ms;
      schedule();
    }
  }

  function drawArrow(ctx: CanvasRenderingContext2D, x1: number, y1: number, x2: number, y2: number, color: string, px: number, alpha: number): void {
    const dx = x2 - x1, dy = y2 - y1;
    const len = Math.hypot(dx, dy);
    if (len < 1) return;
    const ux = dx / len, uy = dy / len;
    const sx = x1 + ux * len * 0.3, sy = y1 + uy * len * 0.3;
    const ex = x1 + ux * len * 0.72, ey = y1 + uy * len * 0.72;
    ctx.save();
    ctx.globalAlpha = alpha;
    ctx.strokeStyle = color;
    ctx.fillStyle = color;
    ctx.lineWidth = px * 3;
    ctx.lineCap = 'round';
    ctx.beginPath();
    ctx.moveTo(sx, sy);
    ctx.lineTo(ex, ey);
    ctx.stroke();
    const head = px * 13;
    ctx.beginPath();
    ctx.moveTo(ex + ux * head, ey + uy * head);
    ctx.lineTo(ex - uy * head * 0.6, ey + ux * head * 0.6);
    ctx.lineTo(ex + uy * head * 0.6, ey - ux * head * 0.6);
    ctx.closePath();
    ctx.fill();
    ctx.restore();
  }

  // ---- 海面几何：所有船团、舰队与标签都必须落在开放海面上 ----
  const NAV_CELL = 20;
  const NAV_CLEARANCE = 3;
  let landRings: LandRing[] = [];
  let navGrid: NavGrid | null = null;
  const routeCache = new Map<string, SeaRoute | null>();
  const seaPointCache = new Map<string, [number, number]>();

  function rebuildSeaGeometry(): void {
    landRings = [];
    navGrid = null;
    routeCache.clear();
    seaPointCache.clear();
    if (!data) return;
    for (const region of data.regions) {
      for (const ring of ringsOf(region.poly)) {
        if (ring.length < 3) continue;
        let minX = Infinity, minY = Infinity, maxX = -Infinity, maxY = -Infinity;
        for (const [pointX, pointY] of ring) {
          minX = Math.min(minX, pointX);
          minY = Math.min(minY, pointY);
          maxX = Math.max(maxX, pointX);
          maxY = Math.max(maxY, pointY);
        }
        landRings.push({ ring, minX, minY, maxX, maxY });
      }
    }
    const cols = Math.floor(data.meta.width / NAV_CELL) + 1;
    const rows = Math.floor(data.meta.height / NAV_CELL) + 1;
    const walkable = new Uint8Array(cols * rows);
    for (let row = 0; row < rows; row++) {
      for (let column = 0; column < cols; column++) {
        const pointX = column * NAV_CELL;
        const pointY = row * NAV_CELL;
        walkable[row * cols + column] = isSeaPoint(pointX, pointY, NAV_CLEARANCE) ? 1 : 0;
      }
    }
    navGrid = { cell: NAV_CELL, cols, rows, walkable };
  }

  function pointOnLand(pointX: number, pointY: number): boolean {
    for (const land of landRings) {
      if (pointX < land.minX || pointX > land.maxX || pointY < land.minY || pointY > land.maxY) continue;
      if (pointInPoly(pointX, pointY, land.ring)) return true;
    }
    return false;
  }

  function pointInSeaZone(pointX: number, pointY: number): boolean {
    if (!data) return false;
    for (const zone of data.sea_zones ?? []) {
      if (ringsOf(zone.poly ?? []).some((ring) => pointInPoly(pointX, pointY, ring))) return true;
    }
    return false;
  }

  /** 中心与整个 clearance 圆盘都不能碰到任何陆地多边形。 */
  function isSeaPoint(pointX: number, pointY: number, clearance = 0): boolean {
    if (!data) return false;
    if (pointX < 0 || pointY < 0 || pointX > data.meta.width || pointY > data.meta.height) return false;
    if (pointOnLand(pointX, pointY)) return false;
    if (clearance <= 0) return true;
    for (const land of landRings) {
      if (pointX < land.minX - clearance || pointX > land.maxX + clearance || pointY < land.minY - clearance || pointY > land.maxY + clearance) continue;
      if (circleIntersectsRing(pointX, pointY, clearance, land.ring)) return false;
    }
    return true;
  }

  function isOpenSeaPoint(pointX: number, pointY: number, clearance = 0): boolean {
    if (!isSeaPoint(pointX, pointY, clearance)) return false;
    return !(data?.sea_zones?.length) || pointInSeaZone(pointX, pointY);
  }

  /**
   * 把任意坐标推到最近的海面：先沿 32 个海洋方向逐圈外推，再退到最近海区中心。
   * clearance 会把船体 / 标签的外沿也一起推出陆地。
   */
  function pushToSea(x: number, y: number, clearance = 0): [number, number] {
    if (!data) return [x, y];
    const cacheKey = `${Math.round(x)}|${Math.round(y)}|${Math.round(clearance * 10)}`;
    const cached = seaPointCache.get(cacheKey);
    if (cached) return cached;
    const remember = (point: [number, number]): [number, number] => {
      if (seaPointCache.size > 6000) seaPointCache.clear();
      seaPointCache.set(cacheKey, point);
      return point;
    };
    if (isOpenSeaPoint(x, y, clearance)) return remember([x, y]);

    const maxRadius = Math.hypot(data.meta.width, data.meta.height);
    const step = Math.max(4, clearance * 0.5);
    for (let radius = step; radius <= maxRadius; radius += step) {
      let best: [number, number] | null = null;
      let bestDistance = Infinity;
      for (let direction = 0; direction < 32; direction++) {
        const angle = (direction / 32) * Math.PI * 2;
        const pointX = x + Math.cos(angle) * radius;
        const pointY = y + Math.sin(angle) * radius;
        if (!isOpenSeaPoint(pointX, pointY, clearance)) continue;
        const distance = (pointX - x) ** 2 + (pointY - y) ** 2;
        if (distance < bestDistance) {
          bestDistance = distance;
          best = [pointX, pointY];
        }
      }
      if (best) return remember(best);
    }

    // 兜底：最近的海区中心；再不行就取任意不落陆的方向。
    const zoneCenters = (data.sea_zones ?? [])
      .map((zone) => [zone.cx, zone.cy] as [number, number])
      .filter(([pointX, pointY]) => isOpenSeaPoint(pointX, pointY, clearance))
      .sort((first, second) => Math.hypot(first[0] - x, first[1] - y) - Math.hypot(second[0] - x, second[1] - y));
    if (zoneCenters.length) return remember(zoneCenters[0]);
    for (let radius = step; radius <= maxRadius; radius += step) {
      for (let direction = 0; direction < 32; direction++) {
        const angle = (direction / 32) * Math.PI * 2;
        const pointX = x + Math.cos(angle) * radius;
        const pointY = y + Math.sin(angle) * radius;
        if (isSeaPoint(pointX, pointY, clearance)) return remember([pointX, pointY]);
      }
    }
    return remember([Math.max(0, Math.min(data.meta.width, x)), Math.max(0, Math.min(data.meta.height, y))]);
  }

  function segmentClear(from: [number, number], to: [number, number], clearance: number): boolean {
    if (!data) return false;
    if (from[0] < 0 || from[1] < 0 || from[0] > data.meta.width || from[1] > data.meta.height) return false;
    if (to[0] < 0 || to[1] < 0 || to[0] > data.meta.width || to[1] > data.meta.height) return false;
    const minX = Math.min(from[0], to[0]) - clearance;
    const maxX = Math.max(from[0], to[0]) + clearance;
    const minY = Math.min(from[1], to[1]) - clearance;
    const maxY = Math.max(from[1], to[1]) + clearance;
    for (const land of landRings) {
      if (maxX < land.minX || minX > land.maxX || maxY < land.minY || minY > land.maxY) continue;
      if (segmentIntersectsRing(from, to, land.ring)) return false;
      if (clearance > 0 && segmentDistanceToRing(from, to, land.ring) <= clearance) return false;
    }
    return true;
  }

  function cellCenter(index: number): [number, number] {
    if (!navGrid) return [0, 0];
    const row = Math.floor(index / navGrid.cols);
    const column = index % navGrid.cols;
    return [column * navGrid.cell, row * navGrid.cell];
  }

  function nearestWalkable(point: [number, number]): number | null {
    if (!navGrid) return null;
    let bestIndex: number | null = null;
    let bestDistance = Infinity;
    for (let index = 0; index < navGrid.walkable.length; index++) {
      if (!navGrid.walkable[index]) continue;
      const center = cellCenter(index);
      const distance = (center[0] - point[0]) ** 2 + (center[1] - point[1]) ** 2;
      if (distance >= bestDistance) continue;
      if (!segmentClear(point, center, NAV_CLEARANCE)) continue;
      bestDistance = distance;
      bestIndex = index;
    }
    return bestIndex;
  }

  function makeRoute(points: [number, number][]): SeaRoute {
    const cumulative = [0];
    for (let index = 1; index < points.length; index++) {
      cumulative.push(cumulative[index - 1] + Math.hypot(points[index][0] - points[index - 1][0], points[index][1] - points[index - 1][1]));
    }
    return { points, cumulative, total: cumulative[cumulative.length - 1] ?? 0 };
  }

  function simplifyRoute(points: [number, number][]): [number, number][] {
    if (points.length < 3) return points;
    const out: [number, number][] = [points[0]];
    let anchor = 0;
    while (anchor < points.length - 1) {
      let farthest = anchor + 1;
      for (let candidate = points.length - 1; candidate > anchor + 1; candidate--) {
        if (segmentClear(points[anchor], points[candidate], NAV_CLEARANCE)) { farthest = candidate; break; }
      }
      out.push(points[farthest]);
      anchor = farthest;
    }
    return out;
  }

  function findGridRoute(start: [number, number], end: [number, number]): SeaRoute | null {
    if (!navGrid) return null;
    const startIndex = nearestWalkable(start);
    const endIndex = nearestWalkable(end);
    if (startIndex === null || endIndex === null) return null;
    const nodeCount = navGrid.walkable.length;
    const costs = new Float32Array(nodeCount);
    costs.fill(Infinity);
    const scores = new Float32Array(nodeCount);
    scores.fill(Infinity);
    const parents = new Int32Array(nodeCount);
    parents.fill(-1);
    const closed = new Uint8Array(nodeCount);
    const heap = new ScoreHeap(scores);
    const endCenter = cellCenter(endIndex);
    const heuristic = (index: number): number => {
      const center = cellCenter(index);
      const deltaX = Math.abs(center[0] - endCenter[0]);
      const deltaY = Math.abs(center[1] - endCenter[1]);
      return Math.max(deltaX, deltaY) + (Math.SQRT2 - 1) * Math.min(deltaX, deltaY);
    };
    costs[startIndex] = 0;
    scores[startIndex] = heuristic(startIndex);
    heap.push(startIndex);
    const directions: [number, number, number][] = [
      [1, 0, 1], [-1, 0, 1], [0, 1, 1], [0, -1, 1],
      [1, 1, Math.SQRT2], [1, -1, Math.SQRT2], [-1, 1, Math.SQRT2], [-1, -1, Math.SQRT2],
    ];
    while (heap.size) {
      const current = heap.pop();
      if (current === undefined || closed[current]) continue;
      if (current === endIndex) break;
      closed[current] = 1;
      const currentRow = Math.floor(current / navGrid.cols);
      const currentColumn = current % navGrid.cols;
      const currentCenter = cellCenter(current);
      for (const [offsetX, offsetY, distance] of directions) {
        const nextColumn = currentColumn + offsetX;
        const nextRow = currentRow + offsetY;
        if (nextColumn < 0 || nextRow < 0 || nextColumn >= navGrid.cols || nextRow >= navGrid.rows) continue;
        const next = nextRow * navGrid.cols + nextColumn;
        if (!navGrid.walkable[next] || closed[next]) continue;
        if (offsetX !== 0 && offsetY !== 0) {
          if (!navGrid.walkable[currentRow * navGrid.cols + nextColumn] || !navGrid.walkable[nextRow * navGrid.cols + currentColumn]) continue;
        }
        if (!segmentClear(currentCenter, cellCenter(next), NAV_CLEARANCE)) continue;
        const tentative = costs[current] + distance * navGrid.cell;
        if (tentative >= costs[next]) continue;
        costs[next] = tentative;
        scores[next] = tentative + heuristic(next);
        parents[next] = current;
        heap.push(next);
      }
    }
    if (parents[endIndex] < 0 && startIndex !== endIndex) return null;
    const centers: [number, number][] = [];
    for (let index = endIndex; index >= 0; index = parents[index]) {
      centers.push(cellCenter(index));
      if (index === startIndex) break;
    }
    centers.reverse();
    return makeRoute(simplifyRoute([start, ...centers, end]));
  }

  /** 海区中心图兜底：海区之间只要直线全程在海面，就允许相连。 */
  function findZoneRoute(start: [number, number], end: [number, number]): SeaRoute | null {
    const zonePoints = (data?.sea_zones ?? [])
      .map((zone) => [zone.cx, zone.cy] as [number, number])
      .filter(([pointX, pointY]) => isSeaPoint(pointX, pointY, NAV_CLEARANCE));
    const points = [start, ...zonePoints, end];
    const costs = new Array<number>(points.length).fill(Infinity);
    const parents = new Array<number>(points.length).fill(-1);
    const visited = new Array<boolean>(points.length).fill(false);
    costs[0] = 0;
    for (let pass = 0; pass < points.length; pass++) {
      let current = -1;
      for (let index = 0; index < points.length; index++) {
        if (!visited[index] && (current < 0 || costs[index] < costs[current])) current = index;
      }
      if (current < 0 || costs[current] === Infinity) break;
      if (current === points.length - 1) break;
      visited[current] = true;
      for (let next = 0; next < points.length; next++) {
        if (visited[next] || !segmentClear(points[current], points[next], NAV_CLEARANCE)) continue;
        const candidate = costs[current] + Math.hypot(points[next][0] - points[current][0], points[next][1] - points[current][1]);
        if (candidate < costs[next]) {
          costs[next] = candidate;
          parents[next] = current;
        }
      }
    }
    const goal = points.length - 1;
    if (costs[goal] === Infinity) return null;
    const route: [number, number][] = [];
    for (let index = goal; index >= 0; index = parents[index]) {
      route.push(points[index]);
      if (index === 0) break;
    }
    route.reverse();
    return makeRoute(simplifyRoute(route));
  }

  function seaRoute(fromId: string, toId: string): SeaRoute | null {
    const key = `${fromId}>${toId}`;
    const cached = routeCache.get(key);
    if (cached !== undefined) return cached;
    const from = endpoint(fromId);
    const to = endpoint(toId);
    if (!from || !to) { routeCache.set(key, null); return null; }
    const start = pushToSea(from[0], from[1], NAV_CLEARANCE);
    const end = pushToSea(to[0], to[1], NAV_CLEARANCE);
    const route = findGridRoute(start, end) ?? findZoneRoute(start, end);
    routeCache.set(key, route);
    return route;
  }

  function routeAt(route: SeaRoute, progress: number): RoutePoint {
    if (!route.points.length) return { x: 0, y: 0, angle: 0 };
    const distance = Math.max(0, Math.min(1, progress)) * route.total;
    let segment = 1;
    while (segment < route.points.length - 1 && route.cumulative[segment] < distance) segment++;
    const from = route.points[segment - 1] ?? route.points[0];
    const to = route.points[segment] ?? from;
    const segmentLength = route.cumulative[segment] - route.cumulative[segment - 1];
    const ratio = segmentLength > 0 ? Math.max(0, Math.min(1, (distance - route.cumulative[segment - 1]) / segmentLength)) : 0;
    return {
      x: from[0] + (to[0] - from[0]) * ratio,
      y: from[1] + (to[1] - from[1]) * ratio,
      angle: Math.atan2(to[1] - from[1], to[0] - from[0]),
    };
  }

  /** 沿折线精确描到 progress；不采样抄近路，避免线段重新切回陆地。 */
  function traceRoute(ctx: CanvasRenderingContext2D, route: SeaRoute, progress = 1): void {
    if (!route.points.length) return;
    const distance = Math.max(0, Math.min(1, progress)) * route.total;
    ctx.beginPath();
    ctx.moveTo(route.points[0][0], route.points[0][1]);
    for (let index = 1; index < route.points.length; index++) {
      if (route.cumulative[index] <= distance) {
        ctx.lineTo(route.points[index][0], route.points[index][1]);
        continue;
      }
      const from = route.points[index - 1];
      const to = route.points[index];
      const segmentLength = route.cumulative[index] - route.cumulative[index - 1];
      const ratio = segmentLength > 0 ? (distance - route.cumulative[index - 1]) / segmentLength : 0;
      ctx.lineTo(from[0] + (to[0] - from[0]) * ratio, from[1] + (to[1] - from[1]) * ratio);
      break;
    }
    ctx.stroke();
  }

  function boxOnSea(centerX: number, centerY: number, width: number, height: number): boolean {
    const halfWidth = width / 2;
    const halfHeight = height / 2;
    if (!data) return false;
    const minX = centerX - halfWidth;
    const maxX = centerX + halfWidth;
    const minY = centerY - halfHeight;
    const maxY = centerY + halfHeight;
    if (minX < 0 || minY < 0 || maxX > data.meta.width || maxY > data.meta.height) return false;
    // 陆地用矩形—多边形精确相交；海区再用 4 地图单位密集采样确认整块文字盒都在海里。
    for (const land of landRings) {
      if (maxX < land.minX || minX > land.maxX || maxY < land.minY || minY > land.maxY) continue;
      if (boxIntersectsRing(minX, minY, maxX, maxY, land.ring)) return false;
    }
    const columns = Math.max(2, Math.ceil(width / 4));
    const rows = Math.max(2, Math.ceil(height / 4));
    for (let column = 0; column <= columns; column++) {
      for (let row = 0; row <= rows; row++) {
        const pointX = minX + (width * column) / columns;
        const pointY = minY + (height * row) / rows;
        if (!pointInSeaZone(pointX, pointY)) return false;
      }
    }
    return true;
  }

  /** 给文字找一个完整落在海面的位置；优先靠近目标，必要时整体推到开阔海面。 */
  function seaLabelPoint(ctx: CanvasRenderingContext2D, text: string, anchorX: number, anchorY: number, px: number): NavalLayout['label'] {
    const fontSize = Math.max(10, 12 * px);
    ctx.font = `700 ${fontSize}px ${SANS}`;
    const width = ctx.measureText(text).width + px * 6;
    const height = fontSize + px * 5;
    const offsets: [number, number][] = [[0, -19], [0, 21], [26, -15], [-26, -15], [32, 9], [-32, 9], [0, -34], [0, 36]];
    for (const [offsetX, offsetY] of offsets) {
      const pointX = anchorX + offsetX * px;
      const pointY = anchorY + offsetY * px;
      if (boxOnSea(pointX, pointY, width, height)) return { x: pointX, y: pointY, width, height };
    }
    if (!data) return null;
    const step = Math.max(6, Math.min(width, height) / 2);
    const maxRadius = Math.min(600, Math.hypot(data.meta.width, data.meta.height));
    for (let radius = step; radius <= maxRadius; radius += step) {
      for (let direction = 0; direction < 32; direction++) {
        const angle = (direction / 32) * Math.PI * 2;
        const pointX = anchorX + Math.cos(angle) * radius;
        const pointY = anchorY + Math.sin(angle) * radius;
        if (boxOnSea(pointX, pointY, width, height)) return { x: pointX, y: pointY, width, height };
      }
    }
    const zoneCenters = (data.sea_zones ?? [])
      .map((zone) => [zone.cx, zone.cy] as [number, number])
      .sort((first, second) => Math.hypot(first[0] - anchorX, first[1] - anchorY) - Math.hypot(second[0] - anchorX, second[1] - anchorY));
    for (const [pointX, pointY] of zoneCenters) {
      if (boxOnSea(pointX, pointY, width, height)) return { x: pointX, y: pointY, width, height };
    }
    const pushed = pushToSea(anchorX, anchorY, Math.hypot(width, height) / 2 + px * 2);
    return boxOnSea(pushed[0], pushed[1], width, height) ? { x: pushed[0], y: pushed[1], width, height } : null;
  }

  function boundsOf(poses: ShipPose[], label: NavalLayout['label']): NavalLayout['bounds'] {
    let minX = Infinity;
    let maxX = -Infinity;
    let minY = Infinity;
    let maxY = -Infinity;
    if (label) {
      minX = label.x - label.width / 2;
      maxX = label.x + label.width / 2;
      minY = label.y - label.height / 2;
      maxY = label.y + label.height / 2;
    }
    for (const pose of poses) {
      const radius = shipExtentRadius(pose.length, pose.width, 0);
      minX = Math.min(minX, pose.x - radius);
      maxX = Math.max(maxX, pose.x + radius);
      minY = Math.min(minY, pose.y - radius);
      maxY = Math.max(maxY, pose.y + radius);
    }
    return { x: minX, y: minY, w: maxX - minX, h: maxY - minY };
  }

  /** 航线两端优先落到对应港口外海，避免从陆地中心起笔。 */
  const ROUTE_CITY: Record<string, string> = {
    uk_north: 'liverpool',
    uk_liverpool: 'liverpool',
    uk_london: 'portsmouth',
    eg_canal: 'port_said',
  };

  /** 航线的两端：港口城市 / 区域中心；图外港口（美国东岸等）落在图幅西缘，按图幅比例取。 */
  function endpoint(id: string): [number, number] | null {
    if (!data) return null;
    const W = data.meta.width, H = data.meta.height;
    const preferredCity = data.cities.find((city) => city.id === ROUTE_CITY[id]);
    if (preferredCity) return [preferredCity.x, preferredCity.y];
    const r = data.regions.find((x) => x.id === id);
    if (r) return [r.cx, r.cy];
    const city = (data.cities ?? []).find((c) => c.id === id || id.endsWith(c.id) || c.id.endsWith(id.split('_').pop() ?? ''));
    if (city) return [city.x, city.y];
    const west: Record<string, [number, number]> = {
      us_ny: [W * 0.045, H * 0.27], us_halifax: [W * 0.045, H * 0.2], us_boston: [W * 0.045, H * 0.23],
      uk_liverpool: [W * 0.3, H * 0.17], ca_: [W * 0.045, H * 0.18],
    };
    if (west[id]) return west[id];
    if (id.startsWith('us_')) return [W * 0.045, H * 0.29];
    return [W * 0.04, H * 0.31];
  }

  /** 航线几何：纯海上折线、当前船位与航向（画线、布局与命中检测共用）。 */
  function convoyGeom(c: { from: string; to: string; progress: number }): {
    route: SeaRoute; total: number; q: (t: number) => [number, number];
    t: number; bx: number; by: number; ang: number;
  } | null {
    const route = seaRoute(c.from, c.to);
    if (!route || !route.points.length) return null;
    const q = (progress: number): [number, number] => {
      const point = routeAt(route, progress);
      return [point.x, point.y];
    };
    const t = Math.max(0.04, Math.min(1, c.progress));
    const current = routeAt(route, t);
    return { route, total: route.total, q, t, bx: current.x, by: current.y, ang: current.angle };
  }

  /** 船团布局：编队中的每艘船与编号标签都再次做海面碰撞检测。 */
  function convoyLayout(
    ctx: CanvasRenderingContext2D,
    c: { id: string; from: string; to: string; progress: number },
    px: number,
  ): (NavalLayout & { geo: NonNullable<ReturnType<typeof convoyGeom>> }) | null {
    const geo = convoyGeom(c);
    if (!geo) return null;
    const length = px * 15;
    const width = px * 6.5;
    const cos = Math.cos(geo.ang), sin = Math.sin(geo.ang);
    const specs: { along: number; across: number; kind: IconKind; scale: number; tint: string }[] = [
      { along: -px * 4, across: px * 13, kind: 'merchant', scale: 0.86, tint: '#d9cdb2' },
      { along: px * 5, across: -px * 12, kind: 'merchant', scale: 0.86, tint: '#d9cdb2' },
      { along: 0, across: 0, kind: 'merchant', scale: 1, tint: CREAM },
      { along: px * 26, across: px * 3, kind: 'destroyer', scale: 0.62, tint: '#b9c4c9' },
    ];
    const poses = specs.map((spec): ShipPose => {
      const rawX = geo.bx + cos * spec.along - sin * spec.across;
      const rawY = geo.by + sin * spec.along + cos * spec.across;
      const poseLength = length * spec.scale;
      const poseWidth = width * spec.scale;
      const [x, y] = pushToSea(rawX, rawY, shipExtentRadius(poseLength, poseWidth, px));
      return { x, y, length: poseLength, width: poseWidth, angle: geo.ang, kind: spec.kind, tint: spec.tint };
    });
    const label = seaLabelPoint(ctx, c.id, geo.bx, geo.by, px);
    return { geo, poses, label, bounds: boundsOf(poses, label) };
  }

  function drawSeaLabel(ctx: CanvasRenderingContext2D, text: string, label: NonNullable<NavalLayout['label']>, px: number, highlight: boolean): void {
    ctx.save();
    ctx.font = `700 ${Math.max(10, 12 * px)}px ${SANS}`;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.lineJoin = 'round';
    ctx.lineWidth = px * 2.6;
    ctx.strokeStyle = 'rgba(12,10,8,0.72)';
    ctx.strokeText(text, label.x, label.y);
    ctx.fillStyle = highlight ? '#ffe9a8' : 'rgba(244,236,214,0.96)';
    ctx.fillText(text, label.x, label.y);
    ctx.restore();
  }

  /** 护航线：淡墨虚线全程 + 细绳已航段 + 精绘船团（商船 + 护航舰）。 */
  function drawConvoy(ctx: CanvasRenderingContext2D, c: { id: string; from: string; to: string; progress: number; threat: number }, px: number): void {
    const layout = convoyLayout(ctx, c, px);
    if (!layout) return;
    const { geo, poses, label } = layout;
    ctx.save();
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.strokeStyle = 'rgba(26,23,20,0.28)';
    ctx.lineWidth = Math.min(px * 1.1, NAV_CLEARANCE * 1.2);
    ctx.setLineDash([5 * px, 5 * px]);
    traceRoute(ctx, geo.route, 1);
    ctx.setLineDash([]);
    ctx.strokeStyle = c.threat > 0.3 ? 'rgba(163,34,26,0.85)' : '#8a6a34';
    ctx.lineWidth = Math.min(px * 2.1, NAV_CLEARANCE * 1.8);
    traceRoute(ctx, geo.route, geo.t);
    for (const pose of poses) {
      drawShipTopDown(ctx, pose.kind, pose.x, pose.y, pose.length, pose.width, pose.angle, pose.tint, INK, px, true);
    }
    if (label) drawSeaLabel(ctx, c.id, label, px, false);
    ctx.restore();
  }

  function drawPin(ctx: CanvasRenderingContext2D, x: number, y: number, capital: boolean, px: number): void {
    const r = px * (capital ? 6.5 : 4.6);
    ctx.save();
    // 针影
    ctx.fillStyle = 'rgba(26,23,20,0.3)';
    ctx.beginPath();
    ctx.ellipse(x + r * 0.9, y + r * 0.5, r * 1.1, r * 0.5, 0.3, 0, Math.PI * 2);
    ctx.fill();
    // 针
    ctx.strokeStyle = INK;
    ctx.lineWidth = px * 1.3;
    ctx.beginPath();
    ctx.moveTo(x, y);
    ctx.lineTo(x - r * 0.5, y - r * 2.3);
    ctx.stroke();
    // 针头
    const hx = x - r * 0.5, hy = y - r * 2.3;
    const g = ctx.createRadialGradient(hx - r * 0.4, hy - r * 0.4, r * 0.1, hx, hy, r * 1.2);
    if (capital) { g.addColorStop(0, '#e6c877'); g.addColorStop(0.55, BRASS_HI); g.addColorStop(1, '#7a5f22'); }
    else { g.addColorStop(0, '#f2ead6'); g.addColorStop(0.6, CREAM); g.addColorStop(1, '#9c8f74'); }
    ctx.fillStyle = g;
    ctx.beginPath();
    ctx.arc(hx, hy, r, 0, Math.PI * 2);
    ctx.fill();
    ctx.strokeStyle = 'rgba(26,23,20,0.75)';
    ctx.lineWidth = px;
    ctx.stroke();
    ctx.restore();
  }

  /**
   * 兵种棋子：同一区域按阵营聚合为 1 枚军团棋子（同区多阵营横向紧凑并排），
   * 绝不再纵向排成一条长龙掉进海里；悬停该棋子即可查看全部下辖部队编制。
   */
  function drawCounters(ctx: CanvasRenderingContext2D, r: MapRegion, list: Unit[], px: number, scale = 1, compact = false): void {
    const W = px * 46 * scale, H = px * 24 * scale, GAP = px * 4 * scale;
    const byOwner = new Map<string, Unit[]>();
    for (const u of list) {
      const arr = byOwner.get(u.owner) ?? [];
      arr.push(u);
      byOwner.set(u.owner, arr);
    }
    const groups = [...byOwner.values()];
    const totalW = groups.length * W + Math.max(0, groups.length - 1) * GAP;
    const baseX = r.cx - totalW / 2;
    const baseY = r.cy - H * 0.25;
    // 局部九宫微偏移：只在本区域周围轻微错开，绝不一路往下推到地图外
    const offsets: [number, number][] = [
      [0, 0], [W + GAP, 0], [-(W + GAP), 0], [0, H + GAP], [0, -(H + GAP)],
      [W + GAP, H + GAP], [-(W + GAP), H + GAP],
    ];
    groups.forEach((grp, idx) => {
      // 主兵种取兵力最强的一支（优先装甲/空军辨识度高）
      const lead = [...grp].sort((a, b) => b.strength - a.strength)[0];
      const strength = grp.reduce((n, u) => n + u.strength, 0);
      const org = grp.reduce((n, u) => n + u.org, 0) / grp.length;
      const morale = grp.reduce((n, u) => n + (u.morale ?? u.org), 0) / grp.length;
      const startX = baseX + idx * (W + GAP);
      const startY = baseY;
      let px0 = startX, py0 = startY;
      let placedOk = false;
      // 小牌只认自己的原位：放不下就不画（前线优先，后方让路）。完整棋子才在九宫格里找空位。
      for (const [ox, oy] of compact ? offsets.slice(0, 1) : offsets) {
        const cx = startX + ox, cy = startY + oy;
        if (!placed.some((q) => cx < q[0] + q[2] && cx + W > q[0] && cy < q[1] + q[3] && cy + H > q[1])) {
          px0 = cx; py0 = cy; placedOk = true; break;
        }
      }
      if (!placedOk) {
        if (compact) return;   // 叠在一起只会糊成一片：悬停地区照样能看驻军
        // 极其拥挤的小区域：轻微叠放但不推出本区
        px0 = startX + idx * px * 6;
        py0 = startY + idx * px * 5;
      }
      placed.push([px0, py0, W, H]);
      const face = UNIT_FACE[lead.owner] ?? UNIT_FACE_DEFAULT;
      const hl = hoverUnit?.region.id === r.id && hoverUnit?.unit.owner === lead.owner;
      drawPiece(ctx, {
        x: px0, y: py0, w: W, h: H, px, scale, face, owner: lead.owner,
        kind: iconKindOf(lead.type, lead.name, lead.id),
        strength, org, morale,
        highlight: hl,
        tag: grp.length > 1 ? `×${grp.length}` : undefined,
        compact,
        drawFlag,
      });
      unitHitboxes.push({ unit: lead, units: grp, region: r, x: px0, y: py0, w: W, h: H });
    });
  }

  /** 海区舰队：两到三艘俯视舰体 + 番号，登记命中盒。 */
  function drawFleets(ctx: CanvasRenderingContext2D, px: number): void {
    const s = store.state;
    if (!s || !data) return;
    const naval = s.war.naval;
    const fleets = naval.fleets ?? [];
    const zones = new Map((data.sea_zones ?? []).map((z) => [z.id, z]));
    for (const f of fleets) {
      const z = zones.get(f.zone);
      if (!z) continue;
      const kind = iconKindOf(f.kind, f.name, f.id);
      const hl = hoverNaval?.kind === 'fleet' && hoverNaval.id === f.id;
      const L = px * (hl ? 17 : 15), Wd = px * 6.5;
      const ang = -0.18;
      const tint = hl ? '#f2e6c8' : '#cfd6d8';
      const offsets: [number, number, number, string][] = [
        [-px * 6, px * 5, 0.82, tint],
        [px * 5, -px * 4, 0.82, tint],
        [0, 0, 1, hl ? CREAM : '#e4dcc6'],
      ];
      const poses = offsets.map(([offsetX, offsetY, scale, poseTint]): ShipPose => {
        const poseLength = L * scale;
        const poseWidth = Wd * scale;
        const [x, y] = pushToSea(z.cx + offsetX, z.cy + offsetY, shipExtentRadius(poseLength, poseWidth, px));
        return { x, y, length: poseLength, width: poseWidth, angle: ang, kind, tint: poseTint };
      });
      for (const pose of poses) {
        drawShipTopDown(ctx, pose.kind, pose.x, pose.y, pose.length, pose.width, pose.angle, pose.tint, INK, px, true);
      }
      const label = seaLabelPoint(ctx, f.name, poses[2].x, poses[2].y, px);
      if (label) drawSeaLabel(ctx, f.name, label, px, hl);
      const bounds = boundsOf(poses, label);
      navalHitboxes.push({
        kind: 'fleet', id: f.id, name: f.name,
        x: bounds.x, y: bounds.y, w: bounds.w, h: bounds.h,
        ships: f.ships, threat: f.threat ?? 0, escorts: f.escorts ?? 0, status: f.status ?? '巡弋',
      });
    }
    // 船团命中盒
    for (const c of naval.convoys) {
      const layout = convoyLayout(ctx, c, px);
      if (!layout) continue;
      navalHitboxes.push({
        kind: 'convoy', id: c.id, name: `船团 ${c.id}`,
        x: layout.bounds.x, y: layout.bounds.y, w: layout.bounds.w, h: layout.bounds.h,
        ships: c.ships ?? 0, threat: c.threat, escorts: c.escorts ?? naval.escorts, status: c.status ?? '航行中',
      });
    }
  }

  function drawCompass(ctx: CanvasRenderingContext2D, cx: number, cy: number, r: number): void {
    ctx.save();
    ctx.translate(cx, cy);
    ctx.strokeStyle = 'rgba(26,23,20,0.55)';
    ctx.fillStyle = 'rgba(239,230,210,0.5)';
    ctx.lineWidth = 1;
    ctx.beginPath(); ctx.arc(0, 0, r, 0, Math.PI * 2); ctx.fill(); ctx.stroke();
    ctx.beginPath(); ctx.arc(0, 0, r * 0.72, 0, Math.PI * 2); ctx.stroke();
    for (let i = 0; i < 8; i++) {
      const a = (i * Math.PI) / 4;
      const long = i % 2 === 0;
      ctx.beginPath();
      ctx.moveTo(0, 0);
      ctx.lineTo(Math.sin(a) * r * (long ? 0.95 : 0.5), -Math.cos(a) * r * (long ? 0.95 : 0.5));
      ctx.strokeStyle = i === 0 ? RED : 'rgba(26,23,20,0.5)';
      ctx.lineWidth = i === 0 ? 2 : 1;
      ctx.stroke();
    }
    ctx.fillStyle = RED;
    ctx.beginPath();
    ctx.moveTo(0, -r * 0.95); ctx.lineTo(r * 0.16, 0); ctx.lineTo(-r * 0.16, 0);
    ctx.closePath(); ctx.fill();
    ctx.fillStyle = 'rgba(26,23,20,0.75)';
    ctx.font = `700 11px ${SANS}`;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillText('北', 0, -r - 9);
    ctx.restore();
  }

  function drawScale(ctx: CanvasRenderingContext2D, x: number, y: number, k: number): void {
    const targets = [50, 100, 200, 400, 800];
    const unit = targets.find((t) => t * k > 70) ?? 800;
    const len = unit * k;
    ctx.save();
    ctx.strokeStyle = 'rgba(26,23,20,0.75)';
    ctx.fillStyle = 'rgba(26,23,20,0.75)';
    ctx.lineWidth = 1.5;
    ctx.beginPath();
    ctx.moveTo(x, y - 5); ctx.lineTo(x, y); ctx.lineTo(x + len, y); ctx.lineTo(x + len, y - 5);
    ctx.stroke();
    ctx.font = `11px ${SANS}`;
    ctx.textAlign = 'left';
    ctx.textBaseline = 'bottom';
    ctx.fillText(`${unit} 公里`, x + 4, y - 3);
    ctx.restore();
  }

  // ---- 信息卡 ----
  let tipFor: string | null = null;

  function hideTip(): void {
    tip.hidden = true;
    tipFor = null;
  }

  const tipStat = (k: string, v: string | number, wide = false): HTMLElement =>
    h('div.mapc__stat', { class: wide ? 'mapc__stat--wide' : undefined }, h('span.mapc__stat-k', null, k), h('span.mapc__stat-v', null, String(v)));

  /** 状态条：名字 + 量条 + 数字。 */
  function tipBar(k: string, ratio: number, text: string, level: 'ok' | 'warn' | 'bad' | 'brass'): HTMLElement {
    const v = Math.max(2, Math.min(100, Math.round(ratio * 100)));
    return h('div.mapc__bar', null,
      h('span.mapc__bar-k', null, k),
      h('span.meter', { class: `meter--${level}` }, h('i.meter__fill', { style: `width:${v}%` })),
      h('span.mapc__bar-v.t-num', null, text));
  }

  /** 区域信息卡。 */
  function showRegionTip(id: string | null, cx = 0, cy = 0): void {
    const s = store.state;
    if (!id || !s || !data) { hideTip(); return; }
    const key = `region:${id}`;
    if (tipFor === key && !tip.hidden) { placeTip(cx, cy); return; }
    tipFor = key;
    tip.className = 'mapc__tip';
    const mr = data.regions.find((r) => r.id === id);
    const lr = s.war.regions.find((r) => r.id === id);
    if (!mr || !lr) { hideTip(); return; }
    const units = s.war.units.filter((u) => u.region === id);
    const ctrl = lr.controller;
    const dots = (n: number) => '●'.repeat(Math.max(0, Math.min(5, n))) + '○'.repeat(Math.max(0, 5 - Math.min(5, n)));
    tip.textContent = '';
    const kids: (Node | null)[] = [
      h('div.mapc__tip-head', null,
        h('span.mapc__swatch', { style: `background:${colorOf(ctrl)}` }),
        h('span.mapc__tip-name', null, lr.name),
        h('span.mapc__tip-ctrl', null, COUNTRY_ZH[ctrl] ?? ctrl)),
      h('div.mapc__tip-grid', null,
        tipStat('地形', TERRAIN_ZH[lr.terrain] ?? lr.terrain),
        tipStat('胜利点', lr.vp),
        tipStat('补给', `${Math.round(lr.supply * 100)}%`),
        tipStat('驻军', units.length ? `${units.length} 部 · ${units.reduce((n, u) => n + u.strength, 0).toFixed(1)} 师` : '无'),
        tipStat('港口', dots(lr.port)),
        tipStat('机场', dots(lr.airbase)),
        tipStat('要塞', dots(lr.fort)),
        tipStat('基建', dots(lr.infra)),
      ),
      units.length
        ? h('div.mapc__tip-units', null, [
            ...units.slice(0, 4).map((u) => h('span.chip', null, `${u.name} · ${UNIT_TYPE_ZH[u.type] ?? u.type}`)),
            units.length > 4 ? h('span.chip', null, `+${units.length - 4}`) : null,
          ])
        : null,
      lr.front ? h('div.mapc__tip-front.t-kai', null, '此区为前线。') : null,
    ];
    for (const kid of kids) if (kid) tip.append(kid);
    tip.hidden = false;
    placeTip(cx, cy);
  }

  /** 情报余波卡：这条情报对这个战区做了什么、还要持续几天。 */
  function showIntelTip(hit: IntelHit, cx = 0, cy = 0): void {
    const m = hit.mark;
    const key = `intel:${m.theater_id}:${m.note}:${m.days_left}`;
    if (tipFor === key && !tip.hidden) { placeTip(cx, cy); return; }
    tipFor = key;
    tip.className = 'mapc__tip mapc__tip--intel';
    tip.textContent = '';
    const bad = m.good === false;
    const kids: (Node | null)[] = [
      h('div.mapc__tip-head', null,
        h('span.mapc__swatch', { style: `background:${bad ? '#a3221a' : '#2e603e'}` }),
        h('span.mapc__tip-name', null, `${m.theater_name || '前线'} · 情报${bad ? '亏空' : '余利'}`),
        h('span.mapc__tip-ctrl', null, m.days_left > 0 ? `还剩 ${m.days_left} 天` : '今天收效')),
      h('div.mapc__tip-hint.t-kai', null, m.note),
      h('div.mapc__tip-front.t-kai', null, bad ? '这段时间：这个战区的准备度与士气每天继续往下掉。' : '这段时间：这个战区的准备度与士气每天继续往上涨。'),
    ];
    for (const kid of kids) if (kid) tip.append(kid);
    tip.hidden = false;
    placeTip(cx, cy);
  }

  /** 兵种编制卡：支持单体或聚合军团，展示完整下辖编制与汇总指标。 */
  function showUnitTip(hit: UnitHit, cx = 0, cy = 0): void {
    const s = store.state;
    if (!s) { hideTip(); return; }
    const grp = hit.units.length ? hit.units : [hit.unit];
    const key = `unit:${hit.region.id}:${hit.unit.owner}:${grp.length}`;
    if (tipFor === key && !tip.hidden) { placeTip(cx, cy); return; }
    tipFor = key;
    tip.className = 'mapc__tip mapc__tip--unit';
    const u = hit.unit;
    const region = s.war.regions.find((r) => r.id === u.region);
    const thId = theaterOf(u);
    const th = s.war.theaters.find((t) => t.id === thId);
    const totalStr = grp.reduce((n, x) => n + x.strength, 0);
    const avgOrg = grp.reduce((n, x) => n + x.org, 0) / grp.length;
    const avgMorale = grp.reduce((n, x) => n + (x.morale ?? x.org), 0) / grp.length;
    const supply = grp.reduce((n, x) => n + (x.supply ?? region?.supply ?? 1), 0) / grp.length;
    const kindZh = UNIT_TYPE_ZH[u.type] ?? u.type;
    const title = grp.length > 1
      ? `${region?.name ?? hit.region.name} · ${COUNTRY_ZH[u.owner] ?? u.owner}军团（${grp.length} 部）`
      : u.name;
    tip.textContent = '';
    const kids: (Node | null)[] = [
      h('div.mapc__tip-head', null,
        h('span.mapc__swatch', { style: `background:${colorOf(u.owner)}` }),
        h('span.mapc__tip-name', null, title),
        h('span.mapc__tip-ctrl', null, COUNTRY_ZH[u.owner] ?? u.owner)),
      h('div.mapc__tip-grid', null,
        tipStat('主力兵种', kindZh),
        tipStat('所在地区', region?.name ?? hit.region.name),
        tipStat('所属战区', th?.name ?? '—'),
        tipStat('当前训令', th ? POSTURE_ZH[th.posture] ?? th.posture : '—'),
      ),
      h('div.mapc__bars', null,
        tipBar('总兵力', Math.min(1, totalStr / Math.max(2, grp.length * 1.5)), `${totalStr.toFixed(1)} 师`, totalStr >= 1 ? 'ok' : totalStr >= 0.6 ? 'warn' : 'bad'),
        tipBar('组织度', avgOrg, `${Math.round(avgOrg * 100)}%`, avgOrg >= 0.6 ? 'ok' : avgOrg >= 0.35 ? 'warn' : 'bad'),
        tipBar('士气', avgMorale, `${Math.round(avgMorale * 100)}%`, avgMorale >= 0.6 ? 'ok' : avgMorale >= 0.35 ? 'warn' : 'bad'),
        tipBar('补给', supply, `${Math.round(supply * 100)}%`, supply >= 0.8 ? 'ok' : supply >= 0.5 ? 'warn' : 'bad'),
      ),
      grp.length > 1
        ? h('div.mapc__tip-units', null, [
            ...grp.slice(0, 4).map((x) =>
              h('span.chip', null, `${x.name}（${UNIT_TYPE_ZH[x.type] ?? x.type} ${x.strength.toFixed(1)}）`)),
            grp.length > 4 ? h('span.chip', null, `+${grp.length - 4}`) : null,
          ])
        : null,
      th && thId
        ? h('button.btn.btn--sm.btn--paper.mapc__tip-btn', {
            type: 'button',
            onClick: (ev: Event) => {
              ev.stopPropagation();
              focusTheater(thId);
              store.setUI({ mapTab: '战区' });
            },
          }, `打开「${th.name}」训令`)
        : null,
    ];
    for (const kid of kids) if (kid) tip.append(kid);
    tip.hidden = false;
    placeTip(cx, cy);
  }

  /** 舰队 / 船团信息卡：规模、U 艇威胁、护航态势。 */
  function showNavalTip(hit: NavalHit, cx = 0, cy = 0): void {
    const s = store.state;
    if (!s) { hideTip(); return; }
    const key = `naval:${hit.kind}:${hit.id}`;
    if (tipFor === key && !tip.hidden) { placeTip(cx, cy); return; }
    tipFor = key;
    tip.className = 'mapc__tip mapc__tip--naval';
    const n = s.war.naval;
    const zone = data?.sea_zones?.find((z) => z.id === (n.fleets ?? []).find((f) => f.id === hit.id)?.zone);
    tip.textContent = '';
    const kids: (Node | null)[] = [
      h('div.mapc__tip-head', null,
        h('span.mapc__swatch', { style: 'background:#5b7f95' }),
        h('span.mapc__tip-name', null, hit.name),
        h('span.mapc__tip-ctrl', null, hit.kind === 'fleet' ? '舰队' : '护航线')),
      h('div.mapc__tip-grid', null,
        tipStat('规模', hit.ships ? `${hit.ships} 艘` : '—'),
        tipStat('护航舰', hit.escorts ? `${hit.escorts} 艘` : `${n.escorts} 艘（全海）`),
        tipStat('海区', zone?.name ?? '—'),
        tipStat('态势', hit.status),
        tipStat('在海 U 艇', `${n.u_boats} 艘`),
        tipStat('周沉没', `${n.sinkings_week.toFixed(2)} 百万吨`),
      ),
      h('div.mapc__bars', null,
        tipBar('U 艇威胁', hit.threat, `${Math.round(hit.threat * 100)}%`, hit.threat >= 0.6 ? 'bad' : hit.threat >= 0.3 ? 'warn' : 'ok'),
        tipBar('护航密度', Math.min(1, (hit.escorts || 0) / Math.max(1, (hit.ships || 1) / 4)), hit.escorts ? `${hit.escorts} 艘` : '不足', (hit.escorts || 0) >= 6 ? 'ok' : (hit.escorts || 0) >= 3 ? 'warn' : 'bad'),
      ),
      h('div.mapc__tip-hint.t-kai', null, '商船吨位决定工厂开工率；护航越密，损失越小。'),
    ];
    for (const kid of kids) if (kid) tip.append(kid);
    tip.hidden = false;
    placeTip(cx, cy);
  }

  /** 战地态势浮卡（契约 24 B6）：战场名 + 状态、双方番号、战力对比、今日战损、劣势修正、一句提示。 */
  function showBattleTip(hit: BattleHit, cx = 0, cy = 0): void {
    const s = store.state;
    if (!s) { hideTip(); return; }
    const b = hit.battle;
    const key = `battle:${hit.id}`;
    if (tipFor === key && !tip.hidden) { placeTip(cx, cy); return; }
    tipFor = key;
    tip.className = 'mapc__tip mapc__tip--battle';
    const progress = battleProgressOf(b);
    const kindZh = b.kind === 'sea' ? '海战' : b.kind === 'air' ? '空战' : '陆战';
    const allied = typeof b.allied_power === 'number' && Number.isFinite(b.allied_power) ? b.allied_power : null;
    const axis = typeof b.axis_power === 'number' && Number.isFinite(b.axis_power) ? b.axis_power : null;
    const mods = Array.isArray(b.modifiers) ? b.modifiers.filter((m) => typeof m === 'string' && m) : [];
    tip.textContent = '';
    const kids: (Node | null)[] = [
      h('div.mapc__tip-head', null,
        h('span.mapc__swatch', { style: 'background:#a3221a' }),
        h('span.mapc__tip-name', null, b.region_name),
        h('span.mapc__tip-ctrl', null, b.status_zh || `${b.theater_name ?? ''}战区 · ${kindZh}`)),
      h('div.mapc__sides', null,
        h('div.mapc__side.mapc__side--axis', null, h('i', null, '攻'), h('span', null, b.attacker_name || '敌军')),
        h('div.mapc__side.mapc__side--allied', null, h('i', null, '守'), h('span', null, b.defender_name || '我军'))),
      h('div.mapc__tip-grid', null,
        tipStat('交战类型', kindZh),
        tipStat('所属战区', b.theater_name || '—'),
        allied !== null && axis !== null ? tipStat('战力对比', `${Math.round(allied)} : ${Math.round(axis)}`) : null,
        b.allied_loss_today ? tipStat('我军今日战损', b.allied_loss_today, true) : null,
        b.axis_loss_today ? tipStat('敌军今日战损', b.axis_loss_today, true) : null,
      ),
      h('div.mapc__bars', null,
        tipBar('战线推进', progress / 100, `我军 ${Math.round(progress)}%`, progress >= 55 ? 'ok' : progress >= 40 ? 'warn' : 'bad')),
      mods.length ? h('div.mapc__mods', null, mods.map((m) => h('span.mapc__mod', { class: modifierDir(m) === 'up' ? 'is-up' : undefined }, m))) : null,
      b.note ? h('div.mapc__tip-hint.t-kai', null, b.note) : null,
      h('div.mapc__tip-cta', null, icon('warning'), h('span', null, '点击下达战地紧急指令')),
    ];
    for (const kid of kids) if (kid) tip.append(kid);
    tip.hidden = false;
    placeTip(cx, cy);
  }

  /**
   * 只挪提示框的位置（强双侧钳制，绝不被画布右边缘或底边缘裁切）。
   * 战地指挥卡开着的时候，浮卡还要绕开它：四个候选位置里挑压住面积最小的那个。
   */
  function placeTip(cx: number, cy: number): void {
    const rect = stage.getBoundingClientRect();
    const maxW = Math.max(200, rect.width - 16);
    const maxH = Math.max(120, rect.height - 16);
    tip.style.maxWidth = `${Math.min(340, maxW)}px`;
    tip.style.maxHeight = `${Math.round(maxH)}px`;
    const tw = tip.offsetWidth || 260;
    const th = tip.offsetHeight || 160;
    const card = stage.querySelector('.battlecard:not([hidden])') as HTMLElement | null;
    const cardBox = card ? (() => {
      const r = card.getBoundingClientRect();
      return { l: r.left - rect.left, t: r.top - rect.top, r: r.right - rect.left, b: r.bottom - rect.top };
    })() : null;
    const clampX = (v: number): number => Math.max(8, Math.min(v, rect.width - tw - 8));
    const clampY = (v: number): number => Math.max(8, Math.min(v, rect.height - th - 8));
    const overlap = (l: number, t: number): number => {
      if (!cardBox) return 0;
      const w = Math.min(l + tw, cardBox.r) - Math.max(l, cardBox.l);
      const h = Math.min(t + th, cardBox.b) - Math.max(t, cardBox.t);
      return w > 0 && h > 0 ? w * h : 0;
    };
    const candidates: [number, number][] = [
      [cx + 18, cy + 18],
      [cx - tw - 18, cy + 18],
      [cx + 18, cy - th - 18],
      [cx - tw - 18, cy - th - 18],
    ];
    let left = clampX(candidates[0][0]);
    let top = clampY(candidates[0][1]);
    let best = overlap(left, top);
    for (const [candX, candY] of candidates) {
      const l = clampX(candX);
      const t = clampY(candY);
      const area = overlap(l, t);
      if (area < best) { best = area; left = l; top = t; }
      if (best === 0) break;
    }
    tip.style.left = `${Math.round(left)}px`;
    tip.style.top = `${Math.round(top)}px`;
  }

  // ---- 交互 ----
  let drag: { x: number; y: number; vx: number; vy: number; moved: boolean } | null = null;

  canvas.addEventListener('pointerdown', (ev) => {
    canvas.setPointerCapture(ev.pointerId);
    drag = { x: ev.clientX, y: ev.clientY, vx: view.x, vy: view.y, moved: false };
    canvas.classList.add('is-drag');
  });
  // 悬停：命中测试（遍历所有区域的多边形）每帧最多做一次，提示框只在换了区域时重建
  let hoverRaf = 0;
  let pendingHover: { cx: number; cy: number } | null = null;
  /** 悬停命中：兵种棋子 > 舰队船团 > 区域。 */
  function runHover(): void {
    hoverRaf = 0;
    const pt = pendingHover;
    pendingHover = null;
    if (!pt || drag) return;
    const [mx, my] = toMap(pt.cx, pt.cy);
    const inBox = (b: { x: number; y: number; w: number; h: number }): boolean =>
      mx >= b.x && mx <= b.x + b.w && my >= b.y && my <= b.y + b.h;
    // 命中优先级跟绘制顺序一致：最后画的压在上面，鼠标压上来就该弹它
    // （情报旗 > 交火标徽 > 兵种棋子 > 舰队船团 > 地区）
    const ih = intelHits.find(inBox) ?? null;
    const bh = ih ? null : battleHits.find(inBox) ?? null;
    const uh = ih || bh ? null : unitHitboxes.find(inBox) ?? null;
    const nh = uh || ih || bh ? null : navalHitboxes.find(inBox) ?? null;
    const tH0 = performance.now();
    const regionHit = uh || nh || bh || ih ? null : data?.regions.find((r) => ringsOf(r.poly).some((ring) => pointInPoly(mx, my, ring))) ?? null;
    const segH = window as unknown as { __mapHoverSeg?: Record<string, number> };
    if (segH.__mapHoverSeg) {
      segH.__mapHoverSeg.hit = (segH.__mapHoverSeg.hit ?? 0) + (performance.now() - tH0);
      segH.__mapHoverSeg.n = (segH.__mapHoverSeg.n ?? 0) + 1;
    }
    const id = regionHit?.id ?? null;
    const changed = id !== hover || uh?.unit.id !== hoverUnit?.unit.id || nh?.id !== hoverNaval?.id || bh?.id !== hoverBattle?.id ||
      ih?.mark.note !== hoverIntel?.mark.note;
    hover = id;
    hoverUnit = uh;
    hoverNaval = nh;
    hoverBattle = bh;
    hoverIntel = ih;
    canvas.style.cursor = uh || nh || bh || ih || id ? 'pointer' : 'grab';
    if (ih) showIntelTip(ih, pt.cx, pt.cy);
    else if (bh) showBattleTip(bh, pt.cx, pt.cy);
    else if (uh) showUnitTip(uh, pt.cx, pt.cy);
    else if (nh) showNavalTip(nh, pt.cx, pt.cy);
    else showRegionTip(id, pt.cx, pt.cy);
    if (changed) schedule();
  }

  canvas.addEventListener('pointermove', (ev) => {
    if (drag) {
      const dx = ev.clientX - drag.x;
      const dy = ev.clientY - drag.y;
      if (Math.abs(dx) + Math.abs(dy) > 3) drag.moved = true;
      view.x = drag.vx + dx;
      view.y = drag.vy + dy;
      clampView();
      userMoved = true;
      markInteract();
      schedule();
      return;
    }
    const rect = canvas.getBoundingClientRect();
    pendingHover = { cx: ev.clientX - rect.left, cy: ev.clientY - rect.top };
    if (!hoverRaf) hoverRaf = requestAnimationFrame(runHover);
  });
  const endDrag = (ev: PointerEvent): void => {
    if (!drag) return;
    const moved = drag.moved;
    drag = null;
    canvas.classList.remove('is-drag');
    if (!moved) {
      const cx = ev.clientX - canvas.getBoundingClientRect().left;
      const cy = ev.clientY - canvas.getBoundingClientRect().top;
      if (hoverBattle) {
        // 点标徽：定位战场并弹出战地指挥卡（可一键干预）
        hideTip();
        store.openBattle(hoverBattle.id);
      } else if (hoverUnit) {
        setTheaterFocus(theaterOf(hoverUnit.unit));
        selected = hoverUnit.region.id;
        schedule();
        showUnitTip(hoverUnit, cx, cy);
      } else if (hoverNaval) {
        schedule();
        showNavalTip(hoverNaval, cx, cy);
      } else if (hoverIntel) {
        showIntelTip(hoverIntel, cx, cy);
      } else {
        setTheaterFocus(null);
        selected = hover;
        schedule();
        showRegionTip(hover, cx, cy);
      }
    }
  };
  canvas.addEventListener('pointerup', endDrag);
  canvas.addEventListener('pointercancel', () => { drag = null; canvas.classList.remove('is-drag'); });
  canvas.addEventListener('pointerleave', (ev) => {
    if (ev.relatedTarget instanceof Node && tip.contains(ev.relatedTarget)) return;
    if (hover || hoverUnit || hoverNaval || hoverBattle || hoverIntel) {
      hover = null; hoverUnit = null; hoverNaval = null; hoverBattle = null; hoverIntel = null; schedule();
    }
    hideTip();
  });
  tip.addEventListener('pointerleave', () => hideTip());
  canvas.addEventListener('wheel', (ev) => {
    ev.preventDefault();
    const rect = canvas.getBoundingClientRect();
    const cx = ev.clientX - rect.left;
    const cy = ev.clientY - rect.top;
    // 触控板 / 高分屏的 deltaY 很小，按"行"滚动时又很大：统一换算成像素再取指数。
    // 一格滚轮（100 像素）约放大两成半；连续快滚单次封顶 1.7 倍，免得一下窜太远。
    const raw = ev.deltaMode === 1 ? ev.deltaY * 33 : ev.deltaMode === 2 ? ev.deltaY * 400 : ev.deltaY;
    let factor = Math.exp(-raw * 0.0026);
    factor = Math.min(1.7, Math.max(0.6, factor));
    const k = Math.max(minK(), Math.min(6, view.k * factor));
    const real = k / view.k;
    view.x = cx - (cx - view.x) * real;
    view.y = cy - (cy - view.y) * real;
    view.k = k;
    userMoved = true;
    markInteract();
    schedule();
    notifyView();
  }, { passive: false });

  // 键盘：方向键平移，＋/－ 缩放，0 复位（没有鼠标也能看地图）
  stage.tabIndex = 0;
  stage.addEventListener('keydown', (ev) => {
    const step = ev.shiftKey ? 180 : 70;
    switch (ev.key) {
      case 'ArrowLeft': panBy(step, 0); break;
      case 'ArrowRight': panBy(-step, 0); break;
      case 'ArrowUp': panBy(0, step); break;
      case 'ArrowDown': panBy(0, -step); break;
      case '+': case '=': zoomBy(1.25); userMoved = true; break;
      case '-': case '_': zoomBy(0.8); userMoved = true; break;
      case '0': userMoved = false; home(); schedule(); break;
      default: return;
    }
    ev.preventDefault();
  });

  const ro = new ResizeObserver(() => resize());
  ro.observe(stage);

  let viewCb: ((rel: number) => void) | null = null;
  const zoomNow = (): number => (fitK ? view.k / fitK : 1);
  function notifyView(): void {
    if (!viewCb || !fitK) return;
    viewCb(view.k / fitK);
  }

  function zoomBy(f: number): void {
    const cx = size.w / 2, cy = size.h / 2;
    const k = Math.max(minK(), Math.min(6, view.k * f));
    const real = k / view.k;
    view.x = cx - (cx - view.x) * real;
    view.y = cy - (cy - view.y) * real;
    view.k = k;
    userMoved = true;
    schedule();
    notifyView();
  }

  return {
    el: stage,
    select(id) {
      selected = id;
      schedule();
    },
    zoomBy,
    focusOn,
    focusTheater,
    focusRegions,
    focusRegion,
    onTheaterFocus(cb) {
      theaterFocusCb = cb;
      cb(theaterFocus);
    },
    reset() {
      userMoved = false;
      setTheaterFocus(null);
      home();
      schedule();
    },
    setInset(right: number) {
      if (Math.abs(right - insetRight) < 1) return;
      insetRight = right;
      if (!userMoved) home();
      schedule();
    },
    zoom() {
      return fitK ? view.k / fitK : 1;
    },
    onView(cb) {
      viewCb = cb;
      cb(zoomNow());
    },
    setMode(m: MapMode) {
      if (m === mapMode) return;
      mapMode = m;
      stage.dataset.mode = m;
      schedule();
    },
    update() {
      const s = store.state;
      if (!s) return;
      // 地图只在战局真的变了才重绘：画布重绘是整页最贵的一件事，
      // 快进时每秒几十次状态更新，不能每次都把整张图重画一遍。
      const sig = warSig(s);
      const bSig = bulletinSig(s);
      if (sig === lastWarSig && bSig === lastBulletinSig && loaded) return;
      const warChanged = sig !== lastWarSig;
      lastWarSig = sig;
      lastBulletinSig = bSig;
      if (warChanged) {
        staticRev = sig.length + ':' + sig.slice(0, 64);   // 战局变了：静态层缓存作废
        tipFor = null;                                        // 提示框内容也要跟着重画
      }
      if (!loaded) {
        loaded = true;
        void loadMap(s).then((r) => {
          data = r.data;
          synthetic = r.synthetic;
          stage.dataset.synthetic = String(synthetic);
          rebuildSeaGeometry();
          if (!synthetic) {
            // 共享边界：加载时算一次
            const byId = new Map(data.regions.map((x) => [x.id, x]));
            shared = [];
            for (const a of data.regions) {
              for (const nid of a.neighbors ?? []) {
                if (nid <= a.id) continue;   // 每对只算一次
                const b = byId.get(nid);
                if (!b) continue;
                const segs = sharedSegs(a, b);
                if (segs.length) shared.push({ a: a.id, b: b.id, segs });
              }
            }
          }
          home();
          if (pendingRegionIds) focusRegions(pendingRegionIds, pendingTheaterFocus);
          else if (pendingRegionFocus) focusRegion(pendingRegionFocus);
          else if (pendingTheaterFocus) focusTheater(pendingTheaterFocus);
          else schedule();
        });
      }
      schedule();
    },
  };
}
