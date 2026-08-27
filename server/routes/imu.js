const express = require("express");
const fs = require("fs");
const path = require("path");
const ImuRecording = require("../models/ImuRecording");
const { deviceAuth } = require("../middleware/deviceAuth");

const router = express.Router();
const RAW_DIR = path.join(__dirname, "..", "..", "ml", "data", "raw");
const CLIP_DIR = path.join(__dirname, "..", "..", "ml", "data", "clips");
const CSV_HEADER = "timestamp_ms,ax,ay,az,gx,gy,gz,label\n";
const VALID_LABELS = new Set([
  "idle",
  "freestyle",
  "backstroke",
  "breaststroke",
  "butterfly",
]);

/** In-memory ring buffer for real-time accel graph (browser polls GET /live). */
const LIVE_MAX = 400;
let liveSamples = [];
let liveUpdatedAt = 0;

function pushLive(samples) {
  for (const s of samples) liveSamples.push(s);
  if (liveSamples.length > LIVE_MAX) {
    liveSamples = liveSamples.slice(liveSamples.length - LIVE_MAX);
  }
  liveUpdatedAt = Date.now();
}

function ensureRawDir() {
  fs.mkdirSync(RAW_DIR, { recursive: true });
}

function ensureClipDir() {
  fs.mkdirSync(CLIP_DIR, { recursive: true });
}

function csvPath(fileName) {
  return path.join(RAW_DIR, fileName);
}

function clipPath(fileName) {
  return path.join(CLIP_DIR, fileName);
}

function normalizeLabel(label) {
  const s = String(label || "idle").toLowerCase().trim();
  return VALID_LABELS.has(s) ? s : "idle";
}

function parseImuCsv(text) {
  const lines = text.split(/\r?\n/).filter((l) => l.trim());
  if (lines.length < 2) return [];
  const samples = [];
  for (let i = 1; i < lines.length; i++) {
    const p = lines[i].split(",");
    if (p.length < 7) continue;
    const t = Number(p[0]);
    const ax = Number(p[1]);
    const ay = Number(p[2]);
    const az = Number(p[3]);
    const gx = Number(p[4]);
    const gy = Number(p[5]);
    const gz = Number(p[6]);
    if (![t, ax, ay, az].every(Number.isFinite)) continue;
    const label = normalizeLabel(p[7] || "idle");
    samples.push({
      t: Math.round(t),
      ax,
      ay,
      az,
      gx: Number.isFinite(gx) ? gx : 0,
      gy: Number.isFinite(gy) ? gy : 0,
      gz: Number.isFinite(gz) ? gz : 0,
      mag: Math.sqrt(ax * ax + ay * ay + az * az),
      label,
    });
  }
  return samples;
}

router.post("/recordings", deviceAuth, async (req, res) => {
  ensureRawDir();
  const label = normalizeLabel(req.body.label);
  const stamp = new Date().toISOString().replace(/[:.]/g, "-");
  const fileName = `${stamp}_${req.device.deviceId}_${label}.csv`;
  const filePath = csvPath(fileName);
  fs.writeFileSync(filePath, CSV_HEADER);

  const recording = await ImuRecording.create({
    deviceId: req.device.deviceId,
    label,
    fileName,
    status: "active",
    sampleCount: 0,
  });

  res.status(201).json({
    id: String(recording._id),
    fileName,
    label,
    status: recording.status,
  });
});

router.post("/recordings/:id/samples", deviceAuth, async (req, res) => {
  const recording = await ImuRecording.findById(req.params.id);
  if (!recording) return res.status(404).json({ error: "recording not found" });
  if (recording.deviceId !== req.device.deviceId) {
    return res.status(403).json({ error: "device mismatch" });
  }
  if (recording.status !== "active") {
    return res.status(409).json({ error: "recording already ended" });
  }

  const samples = Array.isArray(req.body.samples) ? req.body.samples : [];
  if (!samples.length) return res.status(400).json({ error: "samples required" });

  const lines = [];
  for (const s of samples) {
    const t = Number(s.t);
    if (!Number.isFinite(t)) continue;
    const label = normalizeLabel(s.label || recording.label);
    lines.push(
      `${Math.round(t)},${Number(s.ax)},${Number(s.ay)},${Number(s.az)},${Number(s.gx)},${Number(s.gy)},${Number(s.gz)},${label}\n`
    );
  }

  if (!lines.length) return res.status(400).json({ error: "no valid samples" });

  fs.appendFileSync(csvPath(recording.fileName), lines.join(""));
  recording.sampleCount += lines.length;
  await recording.save();

  pushLive(
    samples
      .map((s) => {
        const t = Number(s.t);
        const ax = Number(s.ax);
        const ay = Number(s.ay);
        const az = Number(s.az);
        if (![t, ax, ay, az].every(Number.isFinite)) return null;
        return {
          t: Math.round(t),
          ax,
          ay,
          az,
          mag: Math.sqrt(ax * ax + ay * ay + az * az),
        };
      })
      .filter(Boolean)
  );

  res.json({
    id: String(recording._id),
    added: lines.length,
    sampleCount: recording.sampleCount,
  });
});

router.patch("/recordings/:id/end", deviceAuth, async (req, res) => {
  const recording = await ImuRecording.findById(req.params.id);
  if (!recording) return res.status(404).json({ error: "recording not found" });
  if (recording.deviceId !== req.device.deviceId) {
    return res.status(403).json({ error: "device mismatch" });
  }

  recording.status = "done";
  await recording.save();

  res.json({
    id: String(recording._id),
    fileName: recording.fileName,
    sampleCount: recording.sampleCount,
    downloadUrl: `/api/imu/recordings/${recording._id}/csv`,
  });
});

/** Dashboard: mark every active IMU recording as done */
router.post("/recordings/end-all", async (_req, res) => {
  const result = await ImuRecording.updateMany(
    { status: "active" },
    { $set: { status: "done" } }
  );
  res.json({
    ok: true,
    ended: result.modifiedCount ?? result.nModified ?? 0,
  });
});

router.post("/live", deviceAuth, (req, res) => {
  const samples = Array.isArray(req.body.samples) ? req.body.samples : [];
  if (!samples.length) return res.status(400).json({ error: "samples required" });

  const added = [];
  for (const s of samples) {
    const t = Number(s.t);
    const ax = Number(s.ax);
    const ay = Number(s.ay);
    const az = Number(s.az);
    if (![t, ax, ay, az].every(Number.isFinite)) continue;
    const mag = Math.sqrt(ax * ax + ay * ay + az * az);
    added.push({ t: Math.round(t), ax, ay, az, mag });
  }
  if (!added.length) return res.status(400).json({ error: "no valid samples" });

  pushLive(added);
  res.json({ ok: true, added: added.length, total: liveSamples.length });
});

router.get("/live", (_req, res) => {
  res.json({
    updatedAt: liveUpdatedAt,
    count: liveSamples.length,
    samples: liveSamples,
  });
});

router.get("/recordings", async (_req, res) => {
  const rows = await ImuRecording.find().sort({ createdAt: -1 }).limit(50);
  res.json(
    rows.map((r) => ({
      id: String(r._id),
      deviceId: r.deviceId,
      label: r.label,
      status: r.status,
      sampleCount: r.sampleCount,
      fileName: r.fileName,
      createdAt: r.createdAt,
      downloadUrl: `/api/imu/recordings/${r._id}/csv`,
    }))
  );
});

router.get("/recordings/:id/csv", async (req, res) => {
  const recording = await ImuRecording.findById(req.params.id);
  if (!recording) return res.status(404).json({ error: "recording not found" });

  const filePath = csvPath(recording.fileName);
  if (!fs.existsSync(filePath)) return res.status(404).json({ error: "csv not found" });

  res.setHeader("Content-Type", "text/csv");
  res.setHeader("Content-Disposition", `attachment; filename="${recording.fileName}"`);
  fs.createReadStream(filePath).pipe(res);
});

/** JSON samples for waveform clip UI */
router.get("/recordings/:id/json", async (req, res) => {
  const recording = await ImuRecording.findById(req.params.id);
  if (!recording) return res.status(404).json({ error: "recording not found" });
  const filePath = csvPath(recording.fileName);
  if (!fs.existsSync(filePath)) return res.status(404).json({ error: "csv not found" });
  const samples = parseImuCsv(fs.readFileSync(filePath, "utf8"));
  res.json({
    id: String(recording._id),
    label: recording.label,
    fileName: recording.fileName,
    sampleCount: samples.length,
    samples,
  });
});

/**
 * Save a labeled waveform clip (user-selected range).
 * Body: { label, samples: [{t,ax,ay,az,gx,gy,gz}], note? }
 * or { recordingId, i0, i1, label } to slice server-side.
 */
router.post("/clips", async (req, res) => {
  ensureClipDir();
  const label = normalizeLabel(req.body.label);
  let samples = Array.isArray(req.body.samples) ? req.body.samples : null;

  if (!samples && req.body.recordingId != null) {
    const recording = await ImuRecording.findById(req.body.recordingId);
    if (!recording) return res.status(404).json({ error: "recording not found" });
    const filePath = csvPath(recording.fileName);
    if (!fs.existsSync(filePath)) return res.status(404).json({ error: "csv not found" });
    const all = parseImuCsv(fs.readFileSync(filePath, "utf8"));
    let i0 = Math.max(0, Number(req.body.i0) || 0);
    let i1 = Math.min(all.length, Number(req.body.i1) != null ? Number(req.body.i1) : all.length);
    if (i1 <= i0) return res.status(400).json({ error: "empty range (i0 < i1 required)" });
    samples = all.slice(i0, i1);
  }

  if (!samples || !samples.length) {
    return res.status(400).json({ error: "samples or recordingId+i0+i1 required" });
  }

  const stamp = new Date().toISOString().replace(/[:.]/g, "-");
  const fileName = `${stamp}_clip_${label}.csv`;
  const lines = [CSV_HEADER.trimEnd()];
  for (const s of samples) {
    const t = Number(s.t);
    if (!Number.isFinite(t)) continue;
    lines.push(
      `${Math.round(t)},${Number(s.ax)},${Number(s.ay)},${Number(s.az)},${Number(s.gx) || 0},${Number(s.gy) || 0},${Number(s.gz) || 0},${label}`
    );
  }
  if (lines.length < 2) return res.status(400).json({ error: "no valid samples" });

  fs.writeFileSync(clipPath(fileName), lines.join("\n") + "\n", "utf8");
  res.status(201).json({
    ok: true,
    fileName,
    label,
    sampleCount: lines.length - 1,
    path: `ml/data/clips/${fileName}`,
  });
});

router.get("/clips", (_req, res) => {
  ensureClipDir();
  const files = fs
    .readdirSync(CLIP_DIR)
    .filter((f) => f.endsWith(".csv"))
    .map((f) => {
      const full = clipPath(f);
      const text = fs.readFileSync(full, "utf8");
      const n = Math.max(0, text.split(/\r?\n/).filter((l) => l.trim()).length - 1);
      const m = f.match(/_clip_([a-z]+)\.csv$/i);
      return {
        fileName: f,
        label: m ? m[1].toLowerCase() : "idle",
        sampleCount: n,
        downloadUrl: `/api/imu/clips/${encodeURIComponent(f)}`,
      };
    })
    .sort((a, b) => b.fileName.localeCompare(a.fileName));
  res.json(files);
});

router.get("/clips/:fileName", (req, res) => {
  ensureClipDir();
  const name = path.basename(req.params.fileName);
  if (!name.endsWith(".csv")) return res.status(400).json({ error: "invalid name" });
  const filePath = clipPath(name);
  if (!fs.existsSync(filePath)) return res.status(404).json({ error: "not found" });
  res.setHeader("Content-Type", "text/csv");
  res.setHeader("Content-Disposition", `attachment; filename="${name}"`);
  fs.createReadStream(filePath).pipe(res);
});

router.delete("/recordings/:id", async (req, res) => {
  const recording = await ImuRecording.findById(req.params.id);
  if (!recording) return res.status(404).json({ error: "recording not found" });

  const filePath = csvPath(recording.fileName);
  if (fs.existsSync(filePath)) {
    fs.unlinkSync(filePath);
  }
  await ImuRecording.findByIdAndDelete(req.params.id);

  res.json({ ok: true, id: req.params.id, deletedFile: recording.fileName });
});

/** Dashboard: delete every IMU recording + raw CSV files */
router.post("/recordings/delete-all", async (_req, res) => {
  ensureRawDir();
  const rows = await ImuRecording.find({});
  let deletedFiles = 0;
  for (const r of rows) {
    const filePath = csvPath(r.fileName);
    if (fs.existsSync(filePath)) {
      fs.unlinkSync(filePath);
      deletedFiles += 1;
    }
  }
  // remove any leftover CSVs in raw/
  for (const f of fs.readdirSync(RAW_DIR)) {
    if (!f.endsWith(".csv")) continue;
    try {
      fs.unlinkSync(path.join(RAW_DIR, f));
      deletedFiles += 1;
    } catch (_) {
      /* ignore */
    }
  }
  const del = await ImuRecording.deleteMany({});
  res.json({
    ok: true,
    deletedRecords: del.deletedCount ?? 0,
    deletedFiles,
  });
});

/** Dashboard: delete every clip CSV under ml/data/clips */
router.post("/clips/delete-all", async (_req, res) => {
  ensureClipDir();
  let deletedFiles = 0;
  for (const f of fs.readdirSync(CLIP_DIR)) {
    if (!f.endsWith(".csv")) continue;
    try {
      fs.unlinkSync(clipPath(f));
      deletedFiles += 1;
    } catch (_) {
      /* ignore */
    }
  }
  res.json({ ok: true, deletedFiles });
});

router.get("/export/latest.csv", async (_req, res) => {
  const recording = await ImuRecording.findOne({ status: "done" }).sort({ createdAt: -1 });
  if (!recording) return res.status(404).json({ error: "no recordings" });

  const filePath = csvPath(recording.fileName);
  if (!fs.existsSync(filePath)) return res.status(404).json({ error: "csv not found" });

  res.setHeader("Content-Type", "text/csv");
  res.setHeader("Content-Disposition", `attachment; filename="${recording.fileName}"`);
  fs.createReadStream(filePath).pipe(res);
});

router.get("/export/all.csv", async (_req, res) => {
  ensureRawDir();
  const recordings = await ImuRecording.find({ status: "done" }).sort({ createdAt: 1 });
  if (!recordings.length) return res.status(404).json({ error: "no recordings" });

  res.setHeader("Content-Type", "text/csv");
  res.setHeader("Content-Disposition", 'attachment; filename="imu_all.csv"');

  let headerSent = false;
  for (const rec of recordings) {
    const filePath = csvPath(rec.fileName);
    if (!fs.existsSync(filePath)) continue;
    const text = fs.readFileSync(filePath, "utf8");
    const lines = text.split("\n").filter(Boolean);
    if (!lines.length) continue;
    if (!headerSent) {
      res.write(`${lines[0]},recording_id,file_name\n`);
      headerSent = true;
    }
    for (let i = 1; i < lines.length; i++) {
      res.write(`${lines[i]},${rec._id},${rec.fileName}\n`);
    }
  }
  if (!headerSent) return res.status(404).json({ error: "no csv data" });
  res.end();
});

module.exports = router;
