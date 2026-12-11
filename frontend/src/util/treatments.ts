// 莫兰诊室治疗规则：后端 mind.treatments[] 优先；旧快照或 mock 缺失时按契约同一门槛兜底。
import type { State, TreatmentDef, TreatmentId } from '../types';
import { windowOpen, windowReason } from './v2';

interface TreatmentStatic {
  id: TreatmentId;
  label: string;
  minHours: number;
  allPhaseHours: boolean;
  cooldownDays: number;
  medicalGate: string;
  effectNote: string;
}

export const TREATMENT_IDS: TreatmentId[] = ['rest', 'therapy', 'insulin', 'ect'];

export const TREATMENT_STATIC: Record<TreatmentId, TreatmentStatic> = {
  rest: {
    id: 'rest', label: '卧床休养', minHours: 1, allPhaseHours: false, cooldownDays: 1,
    medicalGate: '今日压力 ≥35%，或睡眠债 ≥2.5 小时，或精力 ≤78%，或正处于前驱 / 发作 / 恢复期',
    effectNote: '补回精力并偿还睡眠债，适合疲惫或心境开始失稳时停工休养',
  },
  therapy: {
    id: 'therapy', label: '心理疏导', minHours: 2, allPhaseHours: false, cooldownDays: 5,
    medicalGate: '存在先兆，或处于前驱 / 发作 / 恢复期，或今日压力 ≥45%，或睡眠债 ≥3.5 小时',
    effectNote: '缓和异态负荷与情绪波动；每次成功会谈计 1 次',
  },
  insulin: {
    id: 'insulin', label: '胰岛素昏迷疗法', minHours: 2, allPhaseHours: true, cooldownDays: 14,
    medicalGate: '仅限抑郁 / 混合 / 精神病性发作期，且严重度 ≥35% 或已持续 ≥5 天',
    effectNote: '缩短中重度发作并拉升效价，但会损伤健康并消耗政权资本',
  },
  ect: {
    id: 'ect', label: '电休克治疗', minHours: 2, allPhaseHours: true, cooldownDays: 21,
    medicalGate: '仅限重度抑郁或精神病性发作；严重度 ≥55%，或抑郁已持续 ≥10 天',
    effectNote: '强力打断重度抑郁或精神病性发作，但会损伤短期记忆与政治声望',
  },
};

const clamp01 = (value: number): number => Math.max(0, Math.min(1, value));

/** 今日压力（0–100）：后端值优先，否则由异态负荷、睡眠债与精力合成。 */
export function dayStressOf(s: State): number {
  if (Number.isFinite(s.mind.day_stress)) return Math.max(0, Math.min(100, s.mind.day_stress as number));
  const m = s.mind;
  const derived = m.allostatic * 0.5 + Math.min(1, m.sleep_debt / 8) * 0.28 + (1 - s.body.energy) * 0.22;
  return clamp01(derived) * 100;
}

/** 治疗累计次数一律取整数；旧后端只有 therapy 浮点值时按 5 次/满值迁移。 */
export function treatmentCount(s: State, id: TreatmentId): number {
  const meds = s.mind.meds;
  if (id === 'rest') return Math.max(0, Math.round(meds.rest_count ?? 0));
  if (id === 'therapy') return Math.max(0, Math.round(meds.therapy_count ?? meds.therapy * 5));
  if (id === 'insulin') return Math.max(0, Math.round(meds.insulin));
  return Math.max(0, Math.round(meds.ect));
}

function medicalReason(s: State, id: TreatmentId): string | null {
  const m = s.mind;
  const stress = dayStressOf(s);
  if (id === 'rest') {
    if (stress >= 35 || m.sleep_debt >= 2.5 || s.body.energy <= 0.78 || m.episode !== 'euthymia') return null;
    return '你现在精力尚可，莫兰认为不必停工卧床';
  }
  if (id === 'therapy') {
    if ((m.warning_signs?.length ?? 0) > 0 || m.episode !== 'euthymia' || stress >= 45 || m.sleep_debt >= 3.5) return null;
    return '当前心境平稳，不必专程安排心理会谈';
  }
  if (id === 'insulin') {
    const active = m.episode === 'depression' || m.episode === 'mixed' || m.episode === 'psychotic';
    if (active && (m.severity >= 0.35 || m.episode_days >= 5)) return null;
    return '胰岛素休克风险极高，仅限中重度发作期由莫兰医生批准实施';
  }
  const active = m.episode === 'depression' || m.episode === 'psychotic';
  if (active && (m.severity >= 0.55 || (m.episode === 'depression' && m.episode_days >= 10))) return null;
  return '电休克是最后手段，仅限重度抑郁或精神病性发作时实施';
}

/** 治疗的时段窗口：后端给了就用后端的；没给按「随时」。 */
export function treatmentWindow(s: State, id: TreatmentId): string {
  const raw = s.mind.treatments?.find((item) => item && item.id === id)?.window;
  return typeof raw === 'string' && raw.trim() ? raw.trim() : '随时';
}

/** mock 与旧快照使用的本地可用性判定；返回空串表示可用。 */
export function treatmentReason(s: State, id: TreatmentId): string {
  const def = TREATMENT_STATIC[id];
  if (s.game.safe_mode && (id === 'insulin' || id === 'ect')) return '安全模式已禁用激进治疗';
  const cooldown = Math.max(0, Math.round(s.mind.treatment_cooldowns?.[id] ?? 0));
  if (cooldown > 0) return `还要冷却 ${cooldown} 天`;
  const medical = medicalReason(s, id);
  if (medical) return medical;
  const window = treatmentWindow(s, id);
  if (!windowOpen(window, s.time?.phase)) return windowReason(def.label, window);
  const hoursLeft = s.hours_left ?? 0;
  if (hoursLeft < def.minHours) return `这一段剩余时间不足，至少需要 ${def.minHours} 小时`;
  return '';
}

/** 按当前状态生成四项治疗；用于 mock 与没有 mind.treatments[] 的旧后端。 */
export function fallbackTreatments(s: State): TreatmentDef[] {
  const hoursLeft = Math.max(0, s.hours_left ?? 0);
  return TREATMENT_IDS.map((id) => {
    const def = TREATMENT_STATIC[id];
    const reason = treatmentReason(s, id);
    return {
      id,
      label: def.label,
      hours: def.allPhaseHours ? Math.max(def.minHours, hoursLeft) : def.minHours,
      all_phase_hours: def.allPhaseHours,
      cooldown_days: Math.max(0, Math.round(s.mind.treatment_cooldowns?.[id] ?? 0)),
      count: treatmentCount(s, id),
      available: !reason,
      reason,
      effect_note: def.effectNote,
      window: treatmentWindow(s, id),
      min_hours: def.minHours,
      cooldown_total_days: def.cooldownDays,
      medical_gate: def.medicalGate,
    };
  });
}

/** UI 统一入口：完整消费后端治疗数组，并补齐旧版本可能缺失的静态说明。 */
export function treatmentsOf(s: State): TreatmentDef[] {
  const raw = s.mind.treatments;
  if (!Array.isArray(raw) || !raw.length) return fallbackTreatments(s);
  const byId = new Map(raw.filter((item) => item && TREATMENT_STATIC[item.id]).map((item) => [item.id, item]));
  return TREATMENT_IDS.map((id) => {
    const def = TREATMENT_STATIC[id];
    const item = byId.get(id);
    if (!item) return fallbackTreatments(s).find((fallback) => fallback.id === id) as TreatmentDef;
    const safeBlocked = s.game.safe_mode && (id === 'insulin' || id === 'ect');
    const backendReason = typeof item.reason === 'string' ? item.reason.trim() : '';
    const localReason = treatmentReason(s, id);
    const reason = safeBlocked ? '安全模式已禁用激进治疗' : backendReason || (item.available ? '' : localReason);
    return {
      ...item,
      id,
      label: item.label || def.label,
      hours: Math.max(0, Number(item.hours ?? def.minHours)),
      all_phase_hours: item.all_phase_hours ?? def.allPhaseHours,
      cooldown_days: Math.max(0, Math.round(item.cooldown_days ?? 0)),
      count: Math.max(0, Math.round(item.count ?? treatmentCount(s, id))),
      available: !safeBlocked && item.available === true && !reason,
      reason,
      effect_note: item.effect_note || def.effectNote,
      // 时段窗口：后端给了就原样带出；没给就不画窗口胶囊（按「随时」处理）
      window: typeof item.window === 'string' && item.window.trim() ? item.window : undefined,
      min_hours: item.min_hours ?? def.minHours,
      cooldown_total_days: item.cooldown_total_days ?? def.cooldownDays,
      medical_gate: item.medical_gate || def.medicalGate,
    };
  });
}
