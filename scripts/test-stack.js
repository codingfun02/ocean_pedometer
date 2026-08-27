#!/usr/bin/env node
/**
 * End-to-end API smoke test (simulates Arduino + dashboard).
 * Run while server is up: node scripts/test-stack.js
 */
const BASE = process.env.BASE_URL || "http://127.0.0.1:3000";
const DEVICE_ID = "OCEAN-PEDO-A7F2";
const DEVICE_SECRET = process.env.DEVICE_SECRET || "ocean-proto-secret";

const headers = {
  "Content-Type": "application/json",
  "X-Device-Id": DEVICE_ID,
  "X-Device-Secret": DEVICE_SECRET,
};

async function req(method, path, body) {
  const res = await fetch(BASE + path, {
    method,
    headers,
    body: body != null ? JSON.stringify(body) : undefined,
  });
  const text = await res.text();
  let data;
  try {
    data = JSON.parse(text);
  } catch {
    data = text;
  }
  if (!res.ok) throw new Error(`${method} ${path} → ${res.status}: ${JSON.stringify(data)}`);
  return data;
}

async function main() {
  const results = [];

  function ok(name) {
    results.push({ name, pass: true });
    console.log(`✓ ${name}`);
  }

  try {
    const health = await req("GET", "/api/health");
    if (!health.ok) throw new Error("health not ok");
    ok(`health (db=${health.db})`);

    const profile = await req("GET", "/api/profile");
    if (!profile.heightCm || profile.efficiencyC == null) throw new Error("profile missing fields");
    ok(`profile (SL=${profile.strokeLengthM}m, C=${profile.efficiencyC})`);

    const updated = await req("PUT", "/api/profile", {
      heightCm: 175,
      efficiencyC: 0.62,
    });
    if (updated.efficiencyC !== 0.62) throw new Error("profile update failed");
    ok("profile update (height=175, C=0.62)");

    const session = await req("POST", "/api/sessions", { locationLabel: "test pool" });
    const sid = session.id;
    if (!sid) throw new Error("no session id");
    ok(`session start (${sid.slice(0, 8)}…)`);

    const tel = await req("POST", `/api/sessions/${sid}/telemetry`, {
      strokesDelta: 10,
      pathDelta: [{ x: 1.2, y: 0.4 }],
      tempC: 28.5,
    });
    if (tel.strokeCount < 10) throw new Error("strokes not accumulated");
    ok(`telemetry (strokes=${tel.strokeCount}, dist=${tel.distanceM}m)`);

    const alert = await req("POST", "/api/alerts", {
      sessionId: sid,
      type: "sound",
      tempC: 28.5,
      message: "test sos",
    });
    if (!alert.id) throw new Error("alert not created");
    ok("SOS alert");

    const ended = await req("PATCH", `/api/sessions/${sid}/end`, { tempC: 29.0 });
    if (ended.status !== "done") throw new Error("session not ended");
    ok("session end");

    const sessions = await req("GET", "/api/sessions");
    if (!sessions.length) throw new Error("no sessions listed");
    ok(`sessions list (${sessions.length} total)`);

    const alerts = await req("GET", "/api/alerts");
    ok(`alerts list (${alerts.length} total)`);

    const index = await fetch(BASE + "/");
    if (!index.ok) throw new Error("dashboard HTML failed");
    ok("dashboard HTML (/)");

    const serial = await fetch(BASE + "/serial-bridge.html");
    if (!serial.ok) throw new Error("serial-bridge.html failed");
    ok("HC-06 serial bridge page");

    const rec = await req("POST", "/api/imu/recordings", { label: "freestyle" });
    const rid = rec.id;
    if (!rid) throw new Error("imu recording not created");
    ok(`imu recording start (${rid.slice(0, 8)}…)`);

    await req("POST", `/api/imu/recordings/${rid}/samples`, {
      samples: [
        { t: 1000, ax: 0.1, ay: -0.2, az: 0.98, gx: 1.2, gy: -0.5, gz: 0.1, label: "freestyle" },
        { t: 1020, ax: 0.2, ay: -0.1, az: 1.01, gx: 1.0, gy: -0.3, gz: 0.2, label: "freestyle" },
      ],
    });
    ok("imu samples upload");

    const imuEnded = await req("PATCH", `/api/imu/recordings/${rid}/end`, {});
    if (imuEnded.sampleCount < 2) throw new Error("imu sample count wrong");
    ok(`imu recording end (${imuEnded.sampleCount} samples)`);

    const csv = await fetch(BASE + imuEnded.downloadUrl);
    if (!csv.ok) throw new Error("imu csv download failed");
    ok("imu csv download");

    console.log("\nAll tests passed:", results.length);
    process.exit(0);
  } catch (err) {
    console.error("\n✗", err.message);
    console.error("\nPassed:", results.filter((r) => r.pass).map((r) => r.name).join(", ") || "none");
    process.exit(1);
  }
}

main();
