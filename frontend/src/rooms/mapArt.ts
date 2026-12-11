// 棋子美术：金属珐琅质感的 NATO 兵种棋子 + 多层次矢量剪影（步兵 / 装甲 / 战斗机 / 轰炸机 /
// 驱逐舰 / 战列舰 / U 艇 / 商船）。全部用路径画，放大到 600% 也不糊，不依赖任何位图。

export type IconKind =
  | 'infantry' | 'armored' | 'artillery'
  | 'fighter' | 'bomber'
  | 'destroyer' | 'battleship' | 'uboat' | 'merchant';

export interface Face { bg: string; fg: string }

/** 兵种 → 图标：后端只给粗粒度 type，这里按番号 / id 细分（轰炸机、驱逐舰、U 艇……）。 */
export function iconKindOf(type: string, name: string, id: string): IconKind {
  const t = (type || '').toLowerCase();
  const hint = `${name} ${id}`.toLowerCase();
  if (t === 'armored' || t === 'tank' || t === 'mechanized') return 'armored';
  if (t === 'artillery' || t === 'gun') return 'artillery';
  if (t === 'air' || t === 'fighter' || t === 'bomber' || t === 'airforce') {
    return /bomber|轰炸|炸/.test(hint) ? 'bomber' : 'fighter';
  }
  if (t === 'naval' || t === 'fleet' || t === 'ship' || t === 'sub') {
    if (/sub|u-?boat|潜艇|u艇/.test(hint)) return 'uboat';
    if (/battleship|capital|战列|主力/.test(hint)) return 'battleship';
    if (/merchant|cargo|convoy|商船|运输/.test(hint)) return 'merchant';
    return 'destroyer';
  }
  return 'infantry';
}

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
 * 兵种剪影，画在 (x,y,w,h) 的盒子里。fg 是主墨色，hi 是高光（珐琅反光），缺省时用 fg 的半透明。
 */
export function drawIcon(
  ctx: CanvasRenderingContext2D,
  kind: IconKind,
  x: number, y: number, w: number, h: number,
  fg: string,
  hi?: string,
): void {
  ctx.save();
  ctx.translate(x, y);
  ctx.strokeStyle = fg;
  ctx.fillStyle = fg;
  ctx.lineCap = 'round';
  ctx.lineJoin = 'round';
  const lw = Math.max(1, h * 0.07);
  ctx.lineWidth = lw;
  const shine = hi ?? 'rgba(255,255,255,0.28)';
  const X = (v: number): number => v * w;
  const Y = (v: number): number => v * h;

  switch (kind) {
    case 'armored': {
      // 履带
      rr(ctx, X(0.04), Y(0.62), X(0.92), Y(0.28), Y(0.14)); ctx.fill();
      // 负重轮（挖空成浅色圆点）
      ctx.fillStyle = shine;
      for (let i = 0; i < 5; i++) {
        ctx.beginPath();
        ctx.arc(X(0.15 + i * 0.175), Y(0.76), Math.max(0.8, Y(0.055)), 0, Math.PI * 2);
        ctx.fill();
      }
      ctx.fillStyle = fg;
      // 车体（前倾装甲）
      ctx.beginPath();
      ctx.moveTo(X(0.07), Y(0.63));
      ctx.lineTo(X(0.15), Y(0.44));
      ctx.lineTo(X(0.84), Y(0.44));
      ctx.lineTo(X(0.95), Y(0.63));
      ctx.closePath(); ctx.fill();
      // 炮塔
      ctx.beginPath();
      ctx.moveTo(X(0.3), Y(0.45));
      ctx.lineTo(X(0.36), Y(0.24));
      ctx.lineTo(X(0.64), Y(0.22));
      ctx.lineTo(X(0.7), Y(0.45));
      ctx.closePath(); ctx.fill();
      // 炮管 + 炮口制退器
      ctx.lineWidth = lw * 1.5;
      ctx.beginPath(); ctx.moveTo(X(0.66), Y(0.32)); ctx.lineTo(X(0.98), Y(0.26)); ctx.stroke();
      ctx.lineWidth = lw * 2.4;
      ctx.beginPath(); ctx.moveTo(X(0.95), Y(0.255)); ctx.lineTo(X(0.99), Y(0.245)); ctx.stroke();
      // 舱盖高光
      ctx.fillStyle = shine;
      ctx.beginPath(); ctx.arc(X(0.47), Y(0.33), Math.max(0.8, Y(0.04)), 0, Math.PI * 2); ctx.fill();
      break;
    }
    case 'artillery': {
      // 炮管（带驻退机）
      ctx.lineWidth = lw * 1.7;
      ctx.beginPath(); ctx.moveTo(X(0.06), Y(0.26)); ctx.lineTo(X(0.84), Y(0.6)); ctx.stroke();
      ctx.lineWidth = lw * 2.6;
      ctx.beginPath(); ctx.moveTo(X(0.28), Y(0.36)); ctx.lineTo(X(0.44), Y(0.45)); ctx.stroke();
      // 炮架
      ctx.lineWidth = lw * 1.3;
      ctx.beginPath(); ctx.moveTo(X(0.32), Y(0.46)); ctx.lineTo(X(0.52), Y(0.9)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.4), Y(0.5)); ctx.lineTo(X(0.2), Y(0.9)); ctx.stroke();
      // 车轮
      ctx.lineWidth = lw * 1.2;
      ctx.beginPath(); ctx.arc(X(0.58), Y(0.72), Y(0.2), 0, Math.PI * 2); ctx.stroke();
      ctx.beginPath(); ctx.arc(X(0.58), Y(0.72), Y(0.06), 0, Math.PI * 2); ctx.fill();
      break;
    }
    case 'fighter': {
      // 侧视战斗机：机身 + 座舱 + 尾翼 + 螺旋桨
      ctx.beginPath();
      ctx.moveTo(X(0.04), Y(0.56));
      ctx.quadraticCurveTo(X(0.18), Y(0.38), X(0.46), Y(0.4));
      ctx.lineTo(X(0.86), Y(0.44));
      ctx.lineTo(X(0.98), Y(0.3));
      ctx.lineTo(X(0.99), Y(0.52));
      ctx.lineTo(X(0.9), Y(0.6));
      ctx.quadraticCurveTo(X(0.5), Y(0.7), X(0.1), Y(0.66));
      ctx.closePath(); ctx.fill();
      // 座舱
      ctx.fillStyle = shine;
      ctx.beginPath();
      ctx.moveTo(X(0.3), Y(0.41)); ctx.quadraticCurveTo(X(0.4), Y(0.28), X(0.5), Y(0.41));
      ctx.closePath(); ctx.fill();
      ctx.fillStyle = fg;
      // 主翼（向下压）
      ctx.beginPath();
      ctx.moveTo(X(0.36), Y(0.58)); ctx.lineTo(X(0.62), Y(0.58)); ctx.lineTo(X(0.54), Y(0.84)); ctx.lineTo(X(0.3), Y(0.84));
      ctx.closePath(); ctx.fill();
      // 螺旋桨
      ctx.lineWidth = lw * 1.1;
      ctx.beginPath(); ctx.moveTo(X(0.05), Y(0.34)); ctx.lineTo(X(0.05), Y(0.82)); ctx.stroke();
      // 起落架
      ctx.beginPath(); ctx.moveTo(X(0.42), Y(0.7)); ctx.lineTo(X(0.42), Y(0.88)); ctx.stroke();
      ctx.beginPath(); ctx.arc(X(0.42), Y(0.9), Math.max(0.8, Y(0.04)), 0, Math.PI * 2); ctx.fill();
      break;
    }
    case 'bomber': {
      // 侧视双发轰炸机：长机身 + 翼下发动机 + 双垂尾
      ctx.beginPath();
      ctx.moveTo(X(0.02), Y(0.54));
      ctx.quadraticCurveTo(X(0.14), Y(0.42), X(0.4), Y(0.42));
      ctx.lineTo(X(0.9), Y(0.46));
      ctx.lineTo(X(0.98), Y(0.26));
      ctx.lineTo(X(0.99), Y(0.5));
      ctx.lineTo(X(0.92), Y(0.58));
      ctx.quadraticCurveTo(X(0.5), Y(0.66), X(0.08), Y(0.62));
      ctx.closePath(); ctx.fill();
      // 座舱
      ctx.fillStyle = shine;
      ctx.beginPath();
      ctx.moveTo(X(0.14), Y(0.44)); ctx.quadraticCurveTo(X(0.22), Y(0.34), X(0.32), Y(0.43));
      ctx.closePath(); ctx.fill();
      ctx.fillStyle = fg;
      // 机翼
      ctx.beginPath();
      ctx.moveTo(X(0.3), Y(0.56)); ctx.lineTo(X(0.66), Y(0.56)); ctx.lineTo(X(0.6), Y(0.76)); ctx.lineTo(X(0.26), Y(0.76));
      ctx.closePath(); ctx.fill();
      // 发动机舱 + 桨
      rr(ctx, X(0.38), Y(0.6), X(0.2), Y(0.16), Y(0.08)); ctx.fill();
      ctx.lineWidth = lw * 1.1;
      ctx.beginPath(); ctx.moveTo(X(0.36), Y(0.58)); ctx.lineTo(X(0.36), Y(0.86)); ctx.stroke();
      // 第二垂尾
      ctx.beginPath();
      ctx.moveTo(X(0.86), Y(0.46)); ctx.lineTo(X(0.92), Y(0.3)); ctx.lineTo(X(0.95), Y(0.46));
      ctx.closePath(); ctx.fill();
      break;
    }
    case 'destroyer': {
      // 侧视驱逐舰：修长舰体 + 舰桥 + 单烟囱 + 前主炮 + 鱼雷发射管
      ctx.beginPath();
      ctx.moveTo(X(0.02), Y(0.62));
      ctx.lineTo(X(0.98), Y(0.62));
      ctx.quadraticCurveTo(X(0.92), Y(0.82), X(0.8), Y(0.86));
      ctx.lineTo(X(0.14), Y(0.86));
      ctx.quadraticCurveTo(X(0.05), Y(0.8), X(0.02), Y(0.62));
      ctx.closePath(); ctx.fill();
      // 舰桥
      ctx.beginPath();
      ctx.moveTo(X(0.34), Y(0.62)); ctx.lineTo(X(0.38), Y(0.42)); ctx.lineTo(X(0.52), Y(0.42)); ctx.lineTo(X(0.56), Y(0.62));
      ctx.closePath(); ctx.fill();
      // 烟囱
      ctx.fillRect(X(0.58), Y(0.34), X(0.08), Y(0.28));
      // 桅杆
      ctx.lineWidth = lw * 0.9;
      ctx.beginPath(); ctx.moveTo(X(0.45), Y(0.42)); ctx.lineTo(X(0.45), Y(0.2)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.4), Y(0.28)); ctx.lineTo(X(0.5), Y(0.28)); ctx.stroke();
      // 前主炮
      rr(ctx, X(0.18), Y(0.5), X(0.12), Y(0.12), Y(0.03)); ctx.fill();
      ctx.lineWidth = lw * 1.2;
      ctx.beginPath(); ctx.moveTo(X(0.2), Y(0.54)); ctx.lineTo(X(0.04), Y(0.46)); ctx.stroke();
      // 后部鱼雷发射管
      ctx.fillRect(X(0.7), Y(0.54), X(0.14), Y(0.08));
      // 舷窗高光
      ctx.fillStyle = shine;
      for (let i = 0; i < 4; i++) ctx.fillRect(X(0.3 + i * 0.14), Y(0.7), X(0.05), Y(0.04));
      break;
    }
    case 'battleship': {
      // 侧视战列舰：长舰体 + 双层上层建筑 + 双烟囱 + 前后主炮塔（双管）
      ctx.beginPath();
      ctx.moveTo(X(0.01), Y(0.6));
      ctx.lineTo(X(0.99), Y(0.6));
      ctx.quadraticCurveTo(X(0.94), Y(0.86), X(0.82), Y(0.9));
      ctx.lineTo(X(0.12), Y(0.9));
      ctx.quadraticCurveTo(X(0.04), Y(0.84), X(0.01), Y(0.6));
      ctx.closePath(); ctx.fill();
      // 上层建筑
      ctx.fillRect(X(0.36), Y(0.42), X(0.26), Y(0.18));
      ctx.fillRect(X(0.42), Y(0.3), X(0.12), Y(0.14));
      // 烟囱
      ctx.fillRect(X(0.56), Y(0.26), X(0.06), Y(0.18));
      ctx.fillRect(X(0.64), Y(0.3), X(0.06), Y(0.14));
      // 桅杆
      ctx.lineWidth = lw * 0.9;
      ctx.beginPath(); ctx.moveTo(X(0.48), Y(0.3)); ctx.lineTo(X(0.48), Y(0.12)); ctx.stroke();
      // 前主炮塔（双管）
      rr(ctx, X(0.14), Y(0.46), X(0.14), Y(0.14), Y(0.03)); ctx.fill();
      ctx.lineWidth = lw * 1.15;
      ctx.beginPath(); ctx.moveTo(X(0.16), Y(0.5)); ctx.lineTo(X(0.02), Y(0.42)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.16), Y(0.55)); ctx.lineTo(X(0.02), Y(0.49)); ctx.stroke();
      // 后主炮塔
      rr(ctx, X(0.72), Y(0.46), X(0.14), Y(0.14), Y(0.03)); ctx.fill();
      ctx.beginPath(); ctx.moveTo(X(0.84), Y(0.5)); ctx.lineTo(X(0.98), Y(0.42)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.84), Y(0.55)); ctx.lineTo(X(0.98), Y(0.49)); ctx.stroke();
      // 舷窗高光
      ctx.fillStyle = shine;
      for (let i = 0; i < 6; i++) ctx.fillRect(X(0.2 + i * 0.11), Y(0.7), X(0.05), Y(0.04));
      break;
    }
    case 'uboat': {
      // 侧视 U 艇：细长艇体 + 指挥塔 + 潜望镜 + 甲板炮
      ctx.beginPath();
      ctx.moveTo(X(0.02), Y(0.6));
      ctx.quadraticCurveTo(X(0.12), Y(0.5), X(0.3), Y(0.5));
      ctx.lineTo(X(0.78), Y(0.5));
      ctx.quadraticCurveTo(X(0.94), Y(0.52), X(0.98), Y(0.62));
      ctx.quadraticCurveTo(X(0.9), Y(0.76), X(0.72), Y(0.76));
      ctx.lineTo(X(0.24), Y(0.76));
      ctx.quadraticCurveTo(X(0.08), Y(0.74), X(0.02), Y(0.6));
      ctx.closePath(); ctx.fill();
      // 指挥塔
      rr(ctx, X(0.42), Y(0.3), X(0.16), Y(0.22), Y(0.05)); ctx.fill();
      // 潜望镜
      ctx.lineWidth = lw * 1.1;
      ctx.beginPath(); ctx.moveTo(X(0.5), Y(0.3)); ctx.lineTo(X(0.5), Y(0.12)); ctx.lineTo(X(0.56), Y(0.12)); ctx.stroke();
      // 甲板炮
      ctx.beginPath(); ctx.moveTo(X(0.28), Y(0.5)); ctx.lineTo(X(0.28), Y(0.42)); ctx.lineTo(X(0.14), Y(0.36)); ctx.stroke();
      // 艇体高光
      ctx.fillStyle = shine;
      ctx.fillRect(X(0.16), Y(0.58), X(0.62), Y(0.04));
      break;
    }
    case 'merchant': {
      // 侧视商船：方头船体 + 货舱口 + 双桅吊杆 + 船尾烟囱
      ctx.beginPath();
      ctx.moveTo(X(0.02), Y(0.58));
      ctx.lineTo(X(0.98), Y(0.58));
      ctx.lineTo(X(0.92), Y(0.88));
      ctx.lineTo(X(0.08), Y(0.88));
      ctx.closePath(); ctx.fill();
      // 货舱口
      ctx.fillRect(X(0.2), Y(0.48), X(0.16), Y(0.1));
      ctx.fillRect(X(0.44), Y(0.48), X(0.16), Y(0.1));
      // 船尾上层建筑 + 烟囱
      ctx.fillRect(X(0.68), Y(0.4), X(0.2), Y(0.18));
      ctx.fillRect(X(0.76), Y(0.24), X(0.08), Y(0.18));
      // 双桅 + 吊杆
      ctx.lineWidth = lw * 1.1;
      ctx.beginPath(); ctx.moveTo(X(0.28), Y(0.48)); ctx.lineTo(X(0.28), Y(0.16)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.52), Y(0.48)); ctx.lineTo(X(0.52), Y(0.16)); ctx.stroke();
      ctx.lineWidth = lw * 0.8;
      ctx.beginPath(); ctx.moveTo(X(0.28), Y(0.26)); ctx.lineTo(X(0.4), Y(0.42)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.52), Y(0.26)); ctx.lineTo(X(0.64), Y(0.42)); ctx.stroke();
      // 舷窗高光
      ctx.fillStyle = shine;
      for (let i = 0; i < 5; i++) ctx.fillRect(X(0.14 + i * 0.15), Y(0.68), X(0.05), Y(0.04));
      break;
    }
    default: {
      // 步兵：交叉步枪（带枪托、护木、刺刀）
      ctx.lineWidth = lw * 1.5;
      ctx.beginPath(); ctx.moveTo(X(0.08), Y(0.14)); ctx.lineTo(X(0.88), Y(0.82)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.92), Y(0.14)); ctx.lineTo(X(0.12), Y(0.82)); ctx.stroke();
      // 枪托
      ctx.beginPath(); ctx.moveTo(X(0.88), Y(0.82)); ctx.lineTo(X(0.99), Y(0.95)); ctx.lineTo(X(0.75), Y(0.95)); ctx.closePath(); ctx.fill();
      ctx.beginPath(); ctx.moveTo(X(0.12), Y(0.82)); ctx.lineTo(X(0.01), Y(0.95)); ctx.lineTo(X(0.25), Y(0.95)); ctx.closePath(); ctx.fill();
      // 刺刀
      ctx.lineWidth = lw * 0.9;
      ctx.beginPath(); ctx.moveTo(X(0.08), Y(0.14)); ctx.lineTo(X(0.02), Y(0.04)); ctx.stroke();
      ctx.beginPath(); ctx.moveTo(X(0.92), Y(0.14)); ctx.lineTo(X(0.98), Y(0.04)); ctx.stroke();
      // 交叉点的高光
      ctx.fillStyle = shine;
      ctx.beginPath(); ctx.arc(X(0.5), Y(0.48), Math.max(0.8, Y(0.05)), 0, Math.PI * 2); ctx.fill();
    }
  }
  ctx.restore();
}

/** 俯视船体（船团用）：船首尖、船身平行、舰桥、烟囱。 */
export function drawShipTopDown(
  ctx: CanvasRenderingContext2D,
  kind: IconKind,
  x: number, y: number, L: number, Wd: number, angle: number,
  tint: string, ink: string, px: number, wake = true,
): void {
  ctx.save();
  ctx.translate(x, y);
  ctx.rotate(angle);
  if (wake) {
    ctx.strokeStyle = 'rgba(239,230,210,0.55)';
    ctx.lineWidth = px * 1.2;
    ctx.beginPath();
    ctx.moveTo(-L * 0.9, -Wd * 0.25); ctx.lineTo(-L * 2.4, -Wd * 1.1);
    ctx.moveTo(-L * 0.9, Wd * 0.25); ctx.lineTo(-L * 2.4, Wd * 1.1);
    ctx.stroke();
  }
  ctx.fillStyle = tint;
  ctx.strokeStyle = ink;
  ctx.lineWidth = px * 1.1;
  ctx.beginPath();
  ctx.moveTo(L, 0);
  ctx.quadraticCurveTo(L * 0.55, -Wd * 0.62, -L * 0.2, -Wd * 0.62);
  ctx.lineTo(-L * 0.86, -Wd * 0.5);
  ctx.quadraticCurveTo(-L, 0, -L * 0.86, Wd * 0.5);
  ctx.lineTo(-L * 0.2, Wd * 0.62);
  ctx.quadraticCurveTo(L * 0.55, Wd * 0.62, L, 0);
  ctx.closePath();
  ctx.fill();
  ctx.stroke();
  // 甲板
  ctx.fillStyle = 'rgba(26,23,20,0.22)';
  ctx.beginPath();
  ctx.moveTo(L * 0.72, 0);
  ctx.quadraticCurveTo(L * 0.4, -Wd * 0.38, -L * 0.2, -Wd * 0.38);
  ctx.lineTo(-L * 0.7, -Wd * 0.3);
  ctx.lineTo(-L * 0.7, Wd * 0.3);
  ctx.lineTo(-L * 0.2, Wd * 0.38);
  ctx.quadraticCurveTo(L * 0.4, Wd * 0.38, L * 0.72, 0);
  ctx.closePath();
  ctx.fill();
  if (kind === 'merchant') {
    // 货舱口
    ctx.fillStyle = 'rgba(239,230,210,0.85)';
    ctx.fillRect(-L * 0.05, -Wd * 0.24, L * 0.22, Wd * 0.48);
    ctx.fillRect(L * 0.26, -Wd * 0.2, L * 0.16, Wd * 0.4);
    // 船尾烟囱
    ctx.fillStyle = '#b08d3e';
    ctx.beginPath();
    ctx.ellipse(-L * 0.42, 0, L * 0.12, Wd * 0.2, 0, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
  } else if (kind === 'uboat') {
    // U 艇：细长 + 指挥塔
    ctx.fillStyle = 'rgba(239,230,210,0.9)';
    ctx.fillRect(-L * 0.12, -Wd * 0.2, L * 0.24, Wd * 0.4);
    ctx.fillStyle = '#a3221a';
    ctx.beginPath();
    ctx.ellipse(0, 0, L * 0.06, Wd * 0.12, 0, 0, Math.PI * 2);
    ctx.fill();
  } else {
    // 军舰：舰桥 + 烟囱 + 前主炮
    ctx.fillStyle = 'rgba(239,230,210,0.9)';
    ctx.fillRect(-L * 0.1, -Wd * 0.26, L * 0.3, Wd * 0.52);
    ctx.fillStyle = '#b08d3e';
    ctx.beginPath();
    ctx.ellipse(-L * 0.34, 0, L * 0.13, Wd * 0.2, 0, 0, Math.PI * 2);
    ctx.fill();
    ctx.stroke();
    ctx.fillStyle = ink;
    ctx.fillRect(L * 0.3, -Wd * 0.1, L * 0.16, Wd * 0.2);
    if (kind === 'battleship') {
      ctx.fillRect(-L * 0.66, -Wd * 0.14, L * 0.16, Wd * 0.28);
    }
  }
  ctx.restore();
}

export interface PieceOpts {
  x: number; y: number; w: number; h: number;
  /** 1 屏幕像素对应的地图长度 */
  px: number;
  scale: number;
  face: Face;
  owner: string;
  kind: IconKind;
  /** 兵力数字（师） */
  strength: number;
  /** 组织度 0..1 */
  org: number;
  /** 士气 0..1（可选） */
  morale?: number;
  /** 悬停 / 选中：烫金边 + 轻微放大 + 柔和投影 */
  highlight?: boolean;
  /** 右上角小字（兵种或数量） */
  tag?: string;
  /** 缩得很小时退化成一枚小牌：只留国旗条与一个色点，不画数字、状态条与徽标（画了也读不清，只会糊成一片）。 */
  compact?: boolean;
  drawFlag: (ctx: CanvasRenderingContext2D, owner: string, x: number, y: number, w: number, h: number) => void;
}

/** 画一枚珐琅棋子：投影 → 黄铜边框 → 珐琅牌面 → 国旗条 → 兵种剪影 → 兵力数字 → 两条状态条。 */
export function drawPiece(ctx: CanvasRenderingContext2D, o: PieceOpts): void {
  const { x, y, w, h, px, scale, face } = o;
  const rad = px * 2.4 * scale;
  const grow = o.highlight ? px * 1.6 : 0;
  const X = x - grow, Y = y - grow, W = w + grow * 2, H = h + grow * 2;
  ctx.save();
  if (o.highlight) {
    // 柔和投影 + 烫金外晕
    ctx.shadowColor = 'rgba(12,10,8,0.55)';
    ctx.shadowBlur = px * 9;
    ctx.shadowOffsetY = px * 3;
    rr(ctx, X, Y, W, H, rad + grow); ctx.fillStyle = 'rgba(240,201,106,0.9)'; ctx.fill();
    ctx.shadowColor = 'transparent';
    ctx.shadowBlur = 0;
    ctx.shadowOffsetY = 0;
  } else {
    ctx.fillStyle = 'rgba(26,23,20,0.42)';
    rr(ctx, X + px * 2, Y + px * 3, W, H, rad); ctx.fill();
  }
  // 黄铜外框
  const rim = ctx.createLinearGradient(0, Y, 0, Y + H);
  rim.addColorStop(0, '#e6c877');
  rim.addColorStop(0.5, '#b08d3e');
  rim.addColorStop(1, '#6f5520');
  ctx.fillStyle = rim;
  rr(ctx, X, Y, W, H, rad); ctx.fill();
  // 珐琅牌面
  const inset = px * 1.3 * scale;
  const fx = X + inset, fy = Y + inset, fw = W - inset * 2, fh = H - inset * 2;
  const g = ctx.createLinearGradient(0, fy, 0, fy + fh);
  g.addColorStop(0, face.bg);
  g.addColorStop(1, 'rgba(0,0,0,0.34)');
  ctx.fillStyle = face.bg;
  rr(ctx, fx, fy, fw, fh, Math.max(1, rad - inset)); ctx.fill();
  ctx.fillStyle = g; ctx.globalAlpha = 0.55;
  rr(ctx, fx, fy, fw, fh, Math.max(1, rad - inset)); ctx.fill();
  ctx.globalAlpha = 1;
  // 珐琅反光：左上角一道斜高光
  ctx.save();
  rr(ctx, fx, fy, fw, fh, Math.max(1, rad - inset)); ctx.clip();
  ctx.fillStyle = 'rgba(255,255,255,0.16)';
  ctx.beginPath();
  ctx.moveTo(fx, fy); ctx.lineTo(fx + fw * 0.55, fy); ctx.lineTo(fx + fw * 0.15, fy + fh); ctx.lineTo(fx, fy + fh);
  ctx.closePath(); ctx.fill();
  // 国旗条（左侧）
  const flagW = px * 7 * scale;
  o.drawFlag(ctx, o.owner, fx, fy, flagW, fh);
  ctx.restore();
  if (o.compact) {
    // 小牌：国旗条 + 一个兵种色点。命中盒与悬停信息卡照旧，数字去信息卡里看。
    const dotX = fx + flagW + (fw - flagW) / 2;
    const dotY = fy + fh / 2;
    const dotR = Math.max(px * 1.2, Math.min(fw - flagW, fh) * 0.24);
    ctx.fillStyle = face.fg;
    ctx.beginPath();
    ctx.arc(dotX, dotY, dotR, 0, Math.PI * 2);
    ctx.fill();
    ctx.restore();
    return;
  }
  // 兵种剪影（居中偏左，与右侧数字区完全隔开，绝不叠字）
  const ix = fx + flagW + px * 2.2 * scale;
  const iy = fy + px * 2.8 * scale;
  const iw = Math.min(px * 13.5 * scale, (fw - flagW) * 0.44);
  const ih = fh - px * 8.6 * scale;
  drawIcon(ctx, o.kind, ix, iy, iw, ih, face.fg, 'rgba(255,255,255,0.3)');
  // 兵力数字（右侧独立数字区，整数省略 .0）
  const strNum = o.strength >= 10 || Math.abs(o.strength - Math.round(o.strength)) < 0.05
    ? String(Math.round(o.strength))
    : o.strength.toFixed(1);
  ctx.fillStyle = face.fg;
  ctx.font = `700 ${px * 10.2 * scale}px "Source Han Sans SC","Noto Sans SC","PingFang SC","Microsoft YaHei",sans-serif`;
  ctx.textAlign = 'right';
  ctx.textBaseline = 'middle';
  ctx.fillText(strNum, fx + fw - px * 2.6 * scale, fy + fh * 0.42);
  // 兵力条 + 组织度条
  const bx = fx + flagW + px * 2 * scale;
  const bw = fw - flagW - px * 4 * scale;
  const by = fy + fh - px * 5.2 * scale;
  const bh = px * 1.6 * scale;
  ctx.fillStyle = 'rgba(26,23,20,0.45)';
  ctx.fillRect(bx, by, bw, bh);
  ctx.fillStyle = face.fg;
  ctx.fillRect(bx, by, bw * Math.max(0.04, Math.min(1, o.strength / 20)), bh);
  ctx.fillStyle = 'rgba(26,23,20,0.45)';
  ctx.fillRect(bx, by + bh + px * 0.8 * scale, bw, bh * 0.75);
  const org = o.morale !== undefined ? (o.org + o.morale) / 2 : o.org;
  ctx.fillStyle = org >= 0.6 ? '#e6c877' : org >= 0.35 ? '#c98b3a' : '#c0392b';
  ctx.fillRect(bx, by + bh + px * 0.8 * scale, bw * Math.max(0.04, Math.min(1, org)), bh * 0.75);
  // 内侧高光
  ctx.strokeStyle = o.highlight ? 'rgba(255,244,214,0.85)' : 'rgba(255,255,255,0.24)';
  ctx.lineWidth = px * (o.highlight ? 1.4 : 0.8);
  rr(ctx, fx + px * 0.6, fy + px * 0.6, fw - px * 1.2, fh - px * 1.2, Math.max(1, rad - inset * 1.5)); ctx.stroke();
  if (o.tag) {
    // 聚合徽标放到棋子右上角外缘小牌上，绝不遮挡图标
    const tw = px * (o.tag.length * 5.2 + 5) * scale;
    const th = px * 8.6 * scale;
    const tx = X + W - tw * 0.82;
    const ty = Y - th * 0.38;
    ctx.fillStyle = '#1a1714';
    rr(ctx, tx, ty, tw, th, px * 2 * scale); ctx.fill();
    ctx.strokeStyle = '#e6c877';
    ctx.lineWidth = px * 0.9;
    rr(ctx, tx, ty, tw, th, px * 2 * scale); ctx.stroke();
    ctx.font = `700 ${px * 6.8 * scale}px "Source Han Sans SC","Noto Sans SC",sans-serif`;
    ctx.textAlign = 'center';
    ctx.textBaseline = 'middle';
    ctx.fillStyle = '#efe6d2';
    ctx.fillText(o.tag, tx + tw / 2, ty + th / 2 + px * 0.2 * scale);
  }
  ctx.restore();
}