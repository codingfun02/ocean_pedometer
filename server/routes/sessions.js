const express = require("express");
const Session = require("../models/Session");
const User = require("../models/User");
const { deviceAuth } = require("../middleware/deviceAuth");
const { applyStrokeMetrics, durationSecOf, sessionDto } = require("../services/sessionMetrics");

const router = express.Router();

async function defaultUser() {
  return User.findOne().sort({ createdAt: 1 });
}

router.post("/", deviceAuth, async (req, res) => {
  const startedAt = req.body.startedAt ? new Date(req.body.startedAt) : new Date();
  const session = new Session({
    deviceId: req.device.deviceId,
    user: req.user._id,
    status: "active",
    startedAt,
    locationLabel: req.body.locationLabel || "",
    tempC: req.body.tempC,
  });
  applyStrokeMetrics(session, req.user);
  await session.save();
  res.status(201).json(sessionDto(session, req.user));
});

/** Dashboard: end every active swim session */
router.post("/end-all", async (_req, res) => {
  const active = await Session.find({ status: "active" });
  const now = new Date();
  let ended = 0;
  for (const session of active) {
    const user = await User.findById(session.user);
    session.status = "done";
    session.endedAt = now;
    applyStrokeMetrics(session, user);
    session.durationSec = durationSecOf(session);
    await session.save();
    ended += 1;
  }
  res.json({ ok: true, ended });
});

router.post("/:id/telemetry", deviceAuth, async (req, res) => {
  const session = await Session.findById(req.params.id);
  if (!session) return res.status(404).json({ error: "session not found" });
  if (session.deviceId !== req.device.deviceId) {
    return res.status(403).json({ error: "device mismatch" });
  }
  if (session.status !== "active") {
    return res.status(409).json({ error: "session already ended" });
  }

  const delta = Number(req.body.strokesDelta) || 0;
  session.strokeCount += Math.max(0, Math.round(delta));

  if (req.body.headingDeg != null) session.headingDeg = Number(req.body.headingDeg);
  if (req.body.tempC != null) session.tempC = Number(req.body.tempC);

  const points = Array.isArray(req.body.pathDelta) ? req.body.pathDelta : [];
  const t = req.body.t ? new Date(req.body.t) : new Date();
  for (const p of points) {
    if (p && Number.isFinite(Number(p.x)) && Number.isFinite(Number(p.y))) {
      session.path.push({ x: Number(p.x), y: Number(p.y), t: p.t ? new Date(p.t) : t });
    }
  }

  applyStrokeMetrics(session, req.user);
  session.durationSec = durationSecOf(session);
  await session.save();
  res.json(sessionDto(session, req.user));
});

router.patch("/:id/end", deviceAuth, async (req, res) => {
  const session = await Session.findById(req.params.id);
  if (!session) return res.status(404).json({ error: "session not found" });
  if (session.deviceId !== req.device.deviceId) {
    return res.status(403).json({ error: "device mismatch" });
  }

  session.status = "done";
  session.endedAt = req.body.endedAt ? new Date(req.body.endedAt) : new Date();
  if (req.body.strokeCount != null) session.strokeCount = Number(req.body.strokeCount);
  if (req.body.tempC != null) session.tempC = Number(req.body.tempC);
  applyStrokeMetrics(session, req.user);
  session.durationSec = durationSecOf(session);
  await session.save();
  res.json(sessionDto(session, req.user));
});

router.get("/", async (req, res) => {
  const user = await defaultUser();
  if (!user) return res.json([]);

  const query = Session.find({ user: user._id }).sort({ startedAt: -1 });
  if (req.query.latest === "1") query.limit(1);
  const sessions = await query;
  res.json(sessions.map((s) => sessionDto(s, user)));
});

router.get("/:id", async (req, res) => {
  const session = await Session.findById(req.params.id);
  if (!session) return res.status(404).json({ error: "session not found" });
  const user = await User.findById(session.user);
  res.json(sessionDto(session, user));
});

module.exports = router;
