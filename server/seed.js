const mongoose = require("mongoose");
const User = require("./models/User");
const Device = require("./models/Device");
const Session = require("./models/Session");
const Alert = require("./models/Alert");
const { applyStrokeMetrics, durationSecOf } = require("./services/sessionMetrics");
const { mongoUri } = require("./db");

const DEVICE_ID = "OCEAN-PEDO-A7F2";

async function seed() {
  const uri = mongoUri();
  if (mongoose.connection.readyState !== 1) {
    await mongoose.connect(uri);
  }

  let user = await User.findOne();
  if (!user) {
    user = await User.create({
      name: "수영자",
      heightCm: 172,
      armLengthCm: 172,
      strokeStyle: "freestyle",
      strokeK: 0.55,
      emergencyContacts: [
        { name: "보호자", phone: "010-1234-5678" },
        { name: "해운대 구조대", phone: "051-000-1195" },
      ],
    });
  }

  let device = await Device.findOne({ deviceId: DEVICE_ID });
  if (!device) {
    device = await Device.create({
      deviceId: DEVICE_ID,
      user: user._id,
      label: "바다 만보기",
      lastSeenAt: new Date(),
    });
  }

  if ((await Session.countDocuments()) === 0) {
    const startedAt = new Date("2026-06-19T13:49:42+09:00");
    const endedAt = new Date("2026-06-19T14:32:00+09:00");
    const session = new Session({
      deviceId: DEVICE_ID,
      user: user._id,
      status: "done",
      startedAt,
      endedAt,
      strokeCount: 1284,
      headingDeg: 214,
      tempC: 31.2,
      locationLabel: "해운대 해변",
      path: [
        { x: 0, y: 0 },
        { x: 80, y: 40 },
        { x: 180, y: 90 },
        { x: 320, y: 140 },
        { x: 480, y: 175 },
        { x: 620, y: 230 },
      ],
    });
    applyStrokeMetrics(session, user);
    session.durationSec = durationSecOf(session);
    await session.save();
  }

  if ((await Alert.countDocuments()) === 0) {
    await Alert.create({
      deviceId: DEVICE_ID,
      user: user._id,
      type: "sound",
      message: "시드: 사운드 임계 초과 (데모)",
      tempC: 31.2,
      occurredAt: new Date("2026-06-19T14:10:00+09:00"),
      sms: [
        {
          name: "보호자",
          phone: "010-1234-5678",
          status: "mocked",
          provider: "mock",
        },
      ],
    });
  }

  console.log("Seed complete:", { user: user._id.toString(), deviceId: DEVICE_ID });
}

if (require.main === module) {
  seed()
    .then(() => mongoose.disconnect())
    .catch((err) => {
      console.error(err);
      process.exit(1);
    });
}

module.exports = { seed, DEVICE_ID };
