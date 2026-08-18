const {
  strokeLengthM,
  estimateDistanceM,
  pacePer100mSec,
  formatPace,
} = require("../config/stroke");

function applyStrokeMetrics(session, user) {
  const k = user?.strokeK;
  session.strokeLengthM = strokeLengthM(user.armLengthCm, k);
  session.distanceM = estimateDistanceM(session.strokeCount, user.armLengthCm, k);
  return session;
}

function durationSecOf(session, now = new Date()) {
  const end = session.endedAt || now;
  const start = session.startedAt;
  if (!start) return 0;
  return Math.max(0, Math.round((end.getTime() - start.getTime()) / 1000));
}

function sessionDto(session, user) {
  const durationSec = session.status === "active" ? durationSecOf(session) : session.durationSec || durationSecOf(session);
  const paceSec = pacePer100mSec(durationSec, session.distanceM);

  return {
    id: String(session._id),
    deviceId: session.deviceId,
    status: session.status,
    startedAt: session.startedAt,
    endedAt: session.endedAt,
    durationSec,
    strokeCount: session.strokeCount,
    strokeLengthM: session.strokeLengthM,
    distanceM: session.distanceM,
    headingDeg: session.headingDeg,
    tempC: session.tempC,
    path: session.path || [],
    locationLabel: session.locationLabel || "",
    pacePer100m: formatPace(paceSec),
    pacePer100mSec: paceSec,
    user: user
      ? {
          name: user.name,
          heightCm: user.heightCm,
          armLengthCm: user.armLengthCm,
          strokeK: user.strokeK,
        }
      : undefined,
  };
}

module.exports = { applyStrokeMetrics, durationSecOf, sessionDto };
