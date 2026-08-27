const mongoose = require("mongoose");

const contactSchema = new mongoose.Schema(
  {
    name: { type: String, required: true, trim: true },
    phone: { type: String, required: true, trim: true },
  },
  { _id: false }
);

const userSchema = new mongoose.Schema(
  {
    name: { type: String, default: "수영자" },
    heightCm: { type: Number, required: true, min: 50, max: 250 },
    /** 양팔 길이(Arm Span) — 키로 추정해 저장 (Arm Span ≈ Height) */
    armLengthCm: { type: Number, required: true, min: 50, max: 280 },
    strokeStyle: { type: String, default: "freestyle" },
    /** 효율성 계수 C (SL = Arm Span × C) */
    strokeK: { type: Number, default: 0.55, min: 0.3, max: 1.5 },
    emergencyContacts: { type: [contactSchema], default: [] },
  },
  { timestamps: true }
);

module.exports = mongoose.model("User", userSchema);
