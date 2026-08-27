const express = require("express");
const User = require("../models/User");
const Session = require("../models/Session");
const {
  strokeLengthFromHeightM,
  estimateArmSpanCm,
  resolveEfficiencyC,
  clampEfficiencyC,
  efficiencyLevel,
  efficiencyLabel,
} = require("../config/stroke");
const { applyStrokeMetrics } = require("../services/sessionMetrics");

const router = express.Router();

function profileDto(user) {
  const c = resolveEfficiencyC(user.strokeK);
  const armSpanCm = estimateArmSpanCm(user.heightCm);
  return {
    id: String(user._id),
    name: user.name,
    heightCm: user.heightCm,
    armLengthCm: armSpanCm,
    armSpanCm,
    armSpanEstimated: true,
    strokeStyle: user.strokeStyle,
    strokeK: c,
    efficiencyC: c,
    efficiencyLevel: efficiencyLevel(c),
    efficiencyLabel: efficiencyLabel(c),
    strokeLengthM: strokeLengthFromHeightM(user.heightCm, c),
    formula: `SL = Arm Span(≈키) × ${c}`,
    emergencyContacts: user.emergencyContacts,
  };
}

router.get("/", async (_req, res) => {
  const user = await User.findOne().sort({ createdAt: 1 });
  if (!user) return res.status(404).json({ error: "no profile" });
  // 예전 영법 보정 기본값(k=1)을 효율성 계수로 쓰지 않도록 한 번 보정
  if (Number(user.strokeK) === 1) {
    user.strokeK = 0.55;
    await user.save();
  }
  res.json(profileDto(user));
});

router.put("/", async (req, res) => {
  const user = await User.findOne().sort({ createdAt: 1 });
  if (!user) return res.status(404).json({ error: "no profile" });

  if (req.body.name != null) user.name = String(req.body.name);
  if (req.body.heightCm != null) user.heightCm = Number(req.body.heightCm);

  // Arm Span은 키로 추정해 저장
  user.armLengthCm = estimateArmSpanCm(user.heightCm);

  const efficiency =
    req.body.efficiencyC != null ? req.body.efficiencyC : req.body.strokeK;
  if (efficiency != null) {
    user.strokeK = clampEfficiencyC(Number(efficiency));
  }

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
