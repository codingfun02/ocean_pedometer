const mongoose = require("mongoose");

const pathPointSchema = new mongoose.Schema(
  {
    x: { type: Number, required: true },
    y: { type: Number, required: true },
    t: { type: Date },
  },
  { _id: false }
);

const sessionSchema = new mongoose.Schema(
  {
    deviceId: { type: String, required: true, index: true },
    user: { type: mongoose.Schema.Types.ObjectId, ref: "User", required: true },
    status: { type: String, enum: ["active", "done"], default: "active" },
    startedAt: { type: Date, required: true },
    endedAt: { type: Date },
    durationSec: { type: Number, default: 0 },
    strokeCount: { type: Number, default: 0 },
    strokeLengthM: { type: Number, default: 0 },
    distanceM: { type: Number, default: 0 },
    headingDeg: { type: Number },
    tempC: { type: Number },
    path: { type: [pathPointSchema], default: [] },
    locationLabel: { type: String, default: "" },
  },
  { timestamps: true }
);

sessionSchema.index({ user: 1, startedAt: -1 });

module.exports = mongoose.model("Session", sessionSchema);
