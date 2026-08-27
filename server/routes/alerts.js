const express = require("express");
const Alert = require("../models/Alert");
const Session = require("../models/Session");
const User = require("../models/User");
const { deviceAuth } = require("../middleware/deviceAuth");
const { notifyContacts } = require("../services/sms");

const router = express.Router();

function alertDto(alert) {
  return {
    id: String(alert._id),
    sessionId: alert.session ? String(alert.session) : null,
    deviceId: alert.deviceId,
    type: alert.type,
    message: alert.message,
    tempC: alert.tempC,
    sms: alert.sms,
    occurredAt: alert.occurredAt,
  };
}

router.post("/", deviceAuth, async (req, res) => {
  let session = null;
  if (req.body.sessionId) {
    session = await Session.findById(req.body.sessionId);
  }
  if (!session) {
    session = await Session.findOne({
      deviceId: req.device.deviceId,
      status: "active",
    }).sort({ startedAt: -1 });
  }

  const ALLOWED = new Set(["sound", "manual", "inactivity", "hypothermia"]);
  const type = ALLOWED.has(req.body.type) ? req.body.type : "sound";
  const occurredAt = req.body.t ? new Date(req.body.t) : new Date();

  const defaultMessages = {
    sound: "사운드 센서 임계 초과 (구조 요청)",
    inactivity: "동작 멈춤 30초 이상 (구조 요청)",
    hypothermia: "체온 35°C 미만 10초 이상 (구조 요청)",
    manual: "수동 구조 요청",
  };
  const message =
    req.body.message ||
    `[바다 만보기] ${defaultMessages[type] || "SOS"}. 장치 ${req.device.deviceId}. ${occurredAt.toLocaleString("ko-KR")}` +
      (req.body.tempC != null ? ` · 체온 ${Number(req.body.tempC).toFixed(1)}°C` : "");

  const sms = await notifyContacts(req.user.emergencyContacts, message);

  const alert = await Alert.create({
    session: session?._id,
    deviceId: req.device.deviceId,
    user: req.user._id,
    type,
    message,
    tempC: req.body.tempC != null ? Number(req.body.tempC) : session?.tempC,
    sms,
    occurredAt,
  });

  res.status(201).json(alertDto(alert));
});

router.get("/", async (_req, res) => {
  const user = await User.findOne().sort({ createdAt: 1 });
  if (!user) return res.json([]);
  const alerts = await Alert.find({ user: user._id }).sort({ occurredAt: -1 }).limit(50);
  res.json(alerts.map(alertDto));
});

module.exports = router;
