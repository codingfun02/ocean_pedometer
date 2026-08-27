const mongoose = require("mongoose");

const smsResultSchema = new mongoose.Schema(
  {
    phone: String,
    name: String,
    status: { type: String, enum: ["sent", "failed", "mocked"], default: "mocked" },
    provider: String,
    error: String,
  },
  { _id: false }
);

const alertSchema = new mongoose.Schema(
  {
    session: { type: mongoose.Schema.Types.ObjectId, ref: "Session" },
    deviceId: { type: String, required: true },
    user: { type: mongoose.Schema.Types.ObjectId, ref: "User" },
    type: {
      type: String,
      enum: ["sound", "manual", "inactivity", "hypothermia"],
      default: "sound",
    },
    message: { type: String, default: "" },
    tempC: { type: Number },
    sms: { type: [smsResultSchema], default: [] },
    occurredAt: { type: Date, default: Date.now },
  },
  { timestamps: true }
);

alertSchema.index({ occurredAt: -1 });

module.exports = mongoose.model("Alert", alertSchema);
