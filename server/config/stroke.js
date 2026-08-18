function strokeFactor() {
  const n = Number(process.env.STROKE_FACTOR);
  return Number.isFinite(n) && n > 0 ? n : 0.82;
}

function strokeStyleK(k) {
  const fromEnv = Number(process.env.STROKE_STYLE_K);
  const fallback = Number.isFinite(fromEnv) && fromEnv > 0 ? fromEnv : 1;
  const n = Number(k);
  return Number.isFinite(n) && n > 0 ? n : fallback;
}

/** 팔 길이(cm) → 평균 스트로크 길이(m). strokeLength = armLength_m * 0.82 * k */
function strokeLengthM(armLengthCm, k) {
  const armM = Number(armLengthCm) / 100;
  if (!Number.isFinite(armM) || armM <= 0) return 0;
  return round3(armM * strokeFactor() * strokeStyleK(k));
}

function estimateDistanceM(strokeCount, armLengthCm, k) {
  const n = Number(strokeCount) || 0;
  return round2(n * strokeLengthM(armLengthCm, k));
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

function round2(n) {
  return Math.round(n * 100) / 100;
}

function round3(n) {
  return Math.round(n * 1000) / 1000;
}

module.exports = {
  strokeFactor,
  strokeStyleK,
  strokeLengthM,
  estimateDistanceM,
  pacePer100mSec,
  formatPace,
};
