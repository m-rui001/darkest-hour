// 地图数据：优先 /assets/map/regions.json（投影后坐标，契约 §9）；
// 取不到时用 war.regions 的 cx/cy 合成一张"方块图"（共享抖动顶点，相邻区域严丝合缝）。
import type { MapCity, MapData, MapLabel, MapRegion, Region, State } from '../types';

const CELL_W = 120;
const CELL_H = 110;

function hash(a: number, b: number): number {
  let x = (a * 374761393 + b * 668265263) | 0;
  x = (x ^ (x >>> 13)) * 1274126177;
  x ^= x >>> 16;
  return ((x >>> 0) % 1000) / 1000;
}

/** 网格顶点抖动：同一顶点坐标 → 同一抖动，相邻格共享边。 */
function vertex(gx: number, gy: number): [number, number] {
  const jx = (hash(gx, gy) - 0.5) * 30;
  const jy = (hash(gy + 91, gx - 17) - 0.5) * 26;
  return [400 + gx * CELL_W + jx, 300 + gy * CELL_H + jy];
}

export const COUNTRY_ZH: Record<string, string> = {
  GBR: '英国', GER: '德国', FRA: '法国', ITA: '意大利', SOV: '苏联', USA: '美国',
  VIC: '维希法国', NEU: '中立', EIR: '爱尔兰', JPN: '日本', BEL: '比利时', NED: '荷兰',
};

export const COUNTRY_COLOR: Record<string, string> = {
  GBR: '#dba39c', GER: '#98a68f', FRA: '#8fabd0', ITA: '#9dbc97', SOV: '#bb746b',
  USA: '#b3cbe0', VIC: '#aab2c0', NEU: '#e4d8b8', EIR: '#e4d8b8',
};

export function colorOf(code: string): string {
  return COUNTRY_COLOR[code] ?? '#d8c9a3';
}

export const TERRAIN_ZH: Record<string, string> = {
  urban: '都市', plains: '平原', hills: '丘陵', mountains: '山地', marsh: '沼泽',
  desert: '沙漠', forest: '森林', coastal: '海岸', river: '河谷',
};

export function synthMap(s: State): MapData {
  const regions: MapRegion[] = s.war.regions.map((r: Region) => {
    const gx = Math.round((r.cx - 400) / CELL_W);
    const gy = Math.round((r.cy - 300) / CELL_H);
    const poly = [
      vertex(gx, gy), vertex(gx + 1, gy), vertex(gx + 1, gy + 1), vertex(gx, gy + 1),
    ];
    return {
      id: r.id, name: r.name, name_en: r.id, owner: r.owner, controller: r.controller,
      terrain: r.terrain, vp: r.vp, port: r.port, airbase: r.airbase, fort: r.fort, infra: r.infra,
      cx: r.cx, cy: r.cy, poly, neighbors: [],
    };
  });

  const cities: MapCity[] = s.war.regions
    .filter((r) => r.terrain === 'urban' || r.vp >= 20)
    .map((r) => ({ id: r.id, name: r.name, x: r.cx, y: r.cy, kind: r.vp >= 50 ? 'capital' : 'city' }));

  const byCtrl = new Map<string, MapRegion[]>();
  for (const r of regions) {
    const list = byCtrl.get(r.controller) ?? [];
    list.push(r);
    byCtrl.set(r.controller, list);
  }
  const labels: MapLabel[] = [];
  for (const [code, list] of byCtrl) {
    if (list.length < 2) continue;
    const cx = list.reduce((a, r) => a + r.cx, 0) / list.length;
    const cy = list.reduce((a, r) => a + r.cy, 0) / list.length;
    labels.push({
      text: COUNTRY_ZH[code] ?? code,
      x: cx,
      y: cy - (list.length > 6 ? 70 : 52),
      size: list.length > 8 ? 46 : list.length > 4 ? 38 : 30,
      angle: (hash(list.length, code.length) - 0.5) * 9,
    });
  }

  // 图幅按合成区域的实际范围推导（外扩一圈），不再写死 2400×1800：
  // 真实地图走 regions.json 的 meta；合成图也要让 MapCanvas 的缩放 / 夹紧算得对。
  let maxX = 0, maxY = 0;
  for (const r of regions) {
    for (const [x, y] of r.poly) {
      if (x > maxX) maxX = x;
      if (y > maxY) maxY = y;
    }
  }
  const width = Math.max(1200, Math.round(maxX + CELL_W * 2));
  const height = Math.max(900, Math.round(maxY + CELL_H * 2));

  return {
    meta: { width, height, projection: 'lambert_conformal_conic', lat0: 50, lon0: 5 },
    regions, sea_zones: [], cities, labels,
  };
}

/** 取地图数据；regions.json 缺失（或被服务器回退成 index.html）时合成。 */
export async function loadMap(s: State): Promise<{ data: MapData; synthetic: boolean }> {
  try {
    const res = await fetch('/assets/map/regions.json', { headers: { Accept: 'application/json' } });
    const type = res.headers.get('content-type') ?? '';
    if (!res.ok || !/json/.test(type)) throw new Error(`HTTP ${res.status} ${type}`);
    const data = (await res.json()) as MapData;
    if (!data || !Array.isArray(data.regions) || data.regions.length === 0) throw new Error('地图数据为空');
    return { data, synthetic: false };
  } catch (err) {
    console.info('[map] 使用合成方块图：', err instanceof Error ? err.message : err);
    return { data: synthMap(s), synthetic: true };
  }
}
