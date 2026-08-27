/** SL = Arm Span(m) × C (efficiency coefficient)
 *  Arm Span은 키로 추정: Arm Span ≈ Height (1:1)
 */
function clampEfficiencyC(c) {
  const n = Number(c);
  if (!Number.isFinite(n) || n <= 0) return 0.55;
  return Math.min(1.5, Math.max(0.3, n));
}

/** 저장된 strokeK → 효율성 계수 C. 예전 영법 보정 기본값 1은 0.55로 해석 */
function resolveEfficiencyC(strokeK) {
  const n = Number(strokeK);
  if (n === 1) return 0.55;
  return clampEfficiencyC(n);
}

function efficiencyLevel(c) {
  const n = resolveEfficiencyC(c);
  if (n < 0.55) return "beginner";
  if (n < 0.7) return "intermediate";
  return "elite";
}

function efficiencyLabel(c) {
  const level = efficiencyLevel(c);
  if (level === "beginner") return "초급~일반인";
  if (level === "intermediate") return "중급자 (Green Zone)";
  return "엘리트 선수";
}

/** 키(cm) → 양팔 길이 추정(cm). 인체측정 근사: Arm Span ≈ Height */
function estimateArmSpanCm(heightCm) {
  const h = Number(heightCm);
  if (!Number.isFinite(h) || h <= 0) return 0;
  return round1(h);
}

/** 양팔 길이(cm) → 평균 스트로크 길이(m). SL = armSpan_m × C */
function strokeLengthM(armSpanCm, efficiencyC) {
  const armM = Number(armSpanCm) / 100;
  if (!Number.isFinite(armM) || armM <= 0) return 0;
  return round3(armM * resolveEfficiencyC(efficiencyC));
}

function strokeLengthFromHeightM(heightCm, efficiencyC) {
  return strokeLengthM(estimateArmSpanCm(heightCm), efficiencyC);
}

function estimateDistanceM(strokeCount, armSpanCm, efficiencyC) {
  const n = Number(strokeCount) || 0;
  return round2(n * strokeLengthM(armSpanCm, efficiencyC));
}

function estimateDistanceFromHeightM(strokeCount, heightCm, efficiencyC) {
  return estimateDistanceM(strokeCount, estimateArmSpanCm(heightCm), efficiencyC);
}

function pacePer100mSec(durationSec, distanceM) {
  const d = Number(distanceM);
  const t = Number(durationSec);
  if (!d || d <= 0 || !t || t <= 0) return null;
  return t / (d / 100);
}

function formatPace(sec) {
  if (sec == null || !Number.isFinite(sec)) return null;
  const m = Math.floor(sec / 60);
  const s = Math.round(sec % 60);
  return `${m}:${String(s).padStart(2, "0")}`;
}

function round1(n) {
  return Math.round(n * 10) / 10;
}

function round2(n) {
  return Math.round(n * 100) / 100;
}

function round3(n) {
  return Math.round(n * 1000) / 1000;
}

module.exports = {
  clampEfficiencyC,
  resolveEfficiencyC,
  efficiencyLevel,
  efficiencyLabel,
  estimateArmSpanCm,
  strokeLengthM,
  strokeLengthFromHeightM,
  estimateDistanceM,
  estimateDistanceFromHeightM,
  pacePer100mSec,
  formatPace,
};
