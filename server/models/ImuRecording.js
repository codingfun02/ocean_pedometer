const mongoose = require("mongoose");

const imuRecordingSchema = new mongoose.Schema(
  {
    deviceId: { type: String, required: true },
    label: { type: String, default: "idle" },
    status: { type: String, enum: ["active", "done"], default: "active" },
    sampleCount: { type: Number, default: 0 },
    fileName: { type: String, required: true },
  },
  { timestamps: true }
);

module.exports = mongoose.model("ImuRecording", imuRecordingSchema);
