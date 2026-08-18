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
    armLengthCm: { type: Number, required: true, min: 20, max: 120 },
    strokeStyle: { type: String, default: "freestyle" },
    strokeK: { type: Number, default: 1 },
    emergencyContacts: { type: [contactSchema], default: [] },
  },
  { timestamps: true }
);

module.exports = mongoose.model("User", userSchema);
