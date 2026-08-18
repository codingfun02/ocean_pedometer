const Device = require("../models/Device");

async function deviceAuth(req, res, next) {
  const deviceId = req.get("X-Device-Id") || req.body.deviceId;
  const secret = req.get("X-Device-Secret");
  const expected = process.env.DEVICE_SECRET || "ocean-proto-secret";

  if (!deviceId) {
    return res.status(401).json({ error: "deviceId required (X-Device-Id or body)" });
  }
  if (secret !== expected) {
    return res.status(401).json({ error: "invalid device secret" });
  }

  const device = await Device.findOne({ deviceId }).populate("user");
  if (!device || !device.user) {
    return res.status(401).json({ error: "unknown deviceId" });
  }

  device.lastSeenAt = new Date();
  await device.save();

  req.device = device;
  req.user = device.user;
  next();
}

module.exports = { deviceAuth };
