const mongoose = require("mongoose");

const deviceSchema = new mongoose.Schema(
  {
    deviceId: { type: String, required: true, unique: true, index: true },
    user: { type: mongoose.Schema.Types.ObjectId, ref: "User", required: true },
    label: { type: String, default: "바다 만보기" },
    lastSeenAt: { type: Date },
  },
  { timestamps: true }
);

module.exports = mongoose.model("Device", deviceSchema);
