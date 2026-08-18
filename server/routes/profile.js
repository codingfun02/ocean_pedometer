const express = require("express");
const User = require("../models/User");
const Session = require("../models/Session");
const { strokeLengthM, strokeFactor, strokeStyleK } = require("../config/stroke");
const { applyStrokeMetrics } = require("../services/sessionMetrics");

const router = express.Router();

function profileDto(user) {
  const k = strokeStyleK(user.strokeK);
  return {
    id: String(user._id),
    name: user.name,
    heightCm: user.heightCm,
    armLengthCm: user.armLengthCm,
    strokeStyle: user.strokeStyle,
    strokeK: k,
    strokeFactor: strokeFactor(),
    strokeLengthM: strokeLengthM(user.armLengthCm, k),
    formula: `팔 길이(m) × ${strokeFactor()} × ${k}`,
    emergencyContacts: user.emergencyContacts,
  };
}

router.get("/", async (_req, res) => {
  const user = await User.findOne().sort({ createdAt: 1 });
  if (!user) return res.status(404).json({ error: "no profile" });
  res.json(profileDto(user));
});

router.put("/", async (req, res) => {
  const user = await User.findOne().sort({ createdAt: 1 });
  if (!user) return res.status(404).json({ error: "no profile" });

  if (req.body.name != null) user.name = String(req.body.name);
  if (req.body.heightCm != null) user.heightCm = Number(req.body.heightCm);
  if (req.body.armLengthCm != null) user.armLengthCm = Number(req.body.armLengthCm);
  if (req.body.strokeK != null) user.strokeK = Number(req.body.strokeK);
  if (req.body.strokeStyle != null) user.strokeStyle = String(req.body.strokeStyle);
  if (Array.isArray(req.body.emergencyContacts)) {
    user.emergencyContacts = req.body.emergencyContacts
      .filter((c) => c && c.phone)
      .slice(0, 3)
      .map((c) => ({ name: String(c.name || "가족"), phone: String(c.phone) }));
  }

  await user.save();

  const sessions = await Session.find({ user: user._id });
  for (const session of sessions) {
    applyStrokeMetrics(session, user);
    await session.save();
  }

  res.json(profileDto(user));
});

module.exports = router;
