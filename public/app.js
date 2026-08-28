const $ = (id) => document.getElementById(id);

let profile = null;
let sessions = [];
let alerts = [];
let selectedId = null;

function fmtInt(n) {
  return Number(n || 0).toLocaleString("ko-KR");
}

function fmtDuration(sec) {
  const s = Math.max(0, Math.round(sec || 0));
  const m = Math.floor(s / 60);
  const r = s % 60;
  return `${m}:${String(r).padStart(2, "0")}`;
}

function fmtTime(iso) {
  if (!iso) return "진행 중";
  return new Date(iso).toLocaleTimeString("ko-KR", { hour12: false });
}

function fmtDate(iso) {
  if (!iso) return "—";
  return new Date(iso).toLocaleDateString("ko-KR", {
    month: "long",
    day: "numeric",
    weekday: "short",
  });
}

async function api(path, options) {
  const res = await fetch(path, {
    headers: { "Content-Type": "application/json" },
    ...options,
  });
  if (!res.ok) {
    const body = await res.json().catch(() => ({}));
    throw new Error(body.error || res.statusText);
  }
  return res.json();
}

function currentSession() {
  if (selectedId) {
    return sessions.find((s) => s.id === selectedId) || sessions[0] || null;
  }
  return sessions[0] || null;
}

function renderClock() {
  const el = $("clock");
  if (!el) return;
  el.textContent = new Date().toLocaleTimeString("ko-KR", {
    hour: "2-digit",
    minute: "2-digit",
    hour12: false,
  });
}

function renderHome() {
  const s = currentSession();
  const p = profile;

  if (p) {
    $("body-height").innerHTML = `${p.heightCm}<small>cm</small>`;
    $("body-arm").innerHTML = `${p.armSpanCm ?? p.armLengthCm}<small>cm</small>`;
    $("stroke-length").innerHTML = `${p.strokeLengthM}<small>m</small>`;
    $("stroke-formula").textContent = p.formula || "SL = Arm Span(≈키) × C";
  }

  if (!s) {
    $("hero-distance").innerHTML = `0<small>m</small>`;
    $("hero-sub").textContent = "세션 없음";
    $("hero-time").textContent = "0:00";
    $("metric-strokes").textContent = "0";
    $("metric-temp").textContent = "—";
    $("metric-pace").textContent = "—";
    $("body-temp").innerHTML = `—<small>°C</small>`;
    $("header-date").textContent = "기록 없음";
    $("detail-temp").textContent = "—";
    return;
  }

  $("hero-distance").innerHTML = `${fmtInt(Math.round(s.distanceM))}<small>m</small>`;
  $("hero-sub").textContent = `스트로크 ${fmtInt(s.strokeCount)} × ${s.strokeLengthM}m`;
  $("hero-time").textContent = fmtDuration(s.durationSec);
  $("metric-strokes").textContent = fmtInt(s.strokeCount);
  const tempStr =
    s.tempC != null && Number.isFinite(Number(s.tempC))
      ? Number(s.tempC).toFixed(1)
      : null;
  $("metric-temp").textContent = tempStr ?? "—";
  $("body-temp").innerHTML = tempStr
    ? `${tempStr}<small>°C</small>`
    : `—<small>°C</small>`;
  $("metric-pace").textContent = s.pacePer100m || "—";
  $("header-date").textContent = fmtDate(s.startedAt);
  $("detail-start").textContent = fmtTime(s.startedAt);
  $("detail-end").textContent = s.endedAt ? fmtTime(s.endedAt) : "진행 중";
  $("detail-status").textContent = s.status === "active" ? "수영 중" : "완료";
  $("detail-device").textContent = s.deviceId;
  $("detail-temp").textContent = tempStr ? `${tempStr} °C` : "—";
}

function renderPath() {
  const s = currentSession();
  const poly = $("swim-polyline");
  const start = $("path-start");
  const end = $("path-end");
  $("path-label").textContent = s?.locationLabel || "상대 좌표 (m)";

  const pts = s?.path || [];
  if (!pts.length) {
    poly.setAttribute("points", "");
    start.setAttribute("r", "0");
    end.setAttribute("r", "0");
    $("path-meta").textContent = "경로 없음 · 스트로크 거리만 사용";
    return;
  }

  const xs = pts.map((p) => p.x);
  const ys = pts.map((p) => p.y);
  const minX = Math.min(...xs);
  const maxX = Math.max(...xs);
  const minY = Math.min(...ys);
  const maxY = Math.max(...ys);
  const pad = 40;
  const spanX = Math.max(maxX - minX, 1);
  const spanY = Math.max(maxY - minY, 1);

  const mapped = pts.map((p) => {
    const x = 80 + ((p.x - minX) / spanX) * (800 - 160);
    const y = 120 + ((p.y - minY) / spanY) * (420 - 160);
    return `${x.toFixed(1)},${y.toFixed(1)}`;
  });

  poly.setAttribute("points", mapped.join(" "));
  const [sx, sy] = mapped[0].split(",");
  const [ex, ey] = mapped[mapped.length - 1].split(",");
  start.setAttribute("cx", sx);
  start.setAttribute("cy", sy);
  start.setAttribute("r", "6");
  end.setAttribute("cx", ex);
  end.setAttribute("cy", ey);
  end.setAttribute("r", "6");
  $("path-meta").textContent = `${pts.length}점 · ${fmtInt(Math.round(s.distanceM))}m`;
}

function smsLabel(status) {
  if (status === "sent") return "문자 발송됨";
  if (status === "failed") return "발송 실패";
  return "목업 발송";
}

const ALERT_TYPE_KO = {
  sound: "사운드 SOS",
  hypothermia: "저체온 구조 요청",
  inactivity: "무동작 구조 요청",
  manual: "수동 구조 요청",
};

function alertTypeLabel(type) {
  return ALERT_TYPE_KO[type] || type;
}

let knownAlertIds = null;
let notifyPermissionAsked = false;
let audioCtx = null;

function ensureAudioCtx() {
  const AC = window.AudioContext || window.webkitAudioContext;
  if (!AC) return null;
  if (!audioCtx) audioCtx = new AC();
  if (audioCtx.state === "suspended") {
    audioCtx.resume().catch(() => {});
  }
  return audioCtx;
}

/** Max-loud siren. Overlapping calls are ignored until the previous finishes. */
let sirenPlayingUntil = 0;
let sirenNodes = [];

function stopAlertSiren() {
  for (const n of sirenNodes) {
    try { n.stop(); } catch (_) {}
  }
  sirenNodes = [];
}

function playAlertSiren() {
  const nowMs = Date.now();
  if (nowMs < sirenPlayingUntil) return; // 중복 사이렌 차단
  sirenPlayingUntil = nowMs + 8500;

  const ctx = ensureAudioCtx();
  if (!ctx) return;
  stopAlertSiren();
  const now = ctx.currentTime;
  const duration = 8;

  const destGain = ctx.createGain();
  destGain.gain.setValueAtTime(1, now);
  destGain.connect(ctx.destination);

  const comp = ctx.createDynamicsCompressor();
  comp.threshold.setValueAtTime(-20, now);
  comp.knee.setValueAtTime(4, now);
  comp.ratio.setValueAtTime(14, now);
  comp.attack.setValueAtTime(0.001, now);
  comp.release.setValueAtTime(0.08, now);
  comp.connect(destGain);

  // Drive hard into compressor so output sits near full scale
  const drive = ctx.createGain();
  drive.gain.setValueAtTime(3.2, now);
  drive.connect(comp);

  const pulse = ctx.createGain();
  pulse.connect(drive);
  // Rapid on/off for urgency (almost continuous)
  for (let i = 0; i < duration * 8; i++) {
    const t = now + i * 0.125;
    pulse.gain.setValueAtTime(1, t);
    pulse.gain.setValueAtTime(0.35, t + 0.08);
  }
  pulse.gain.setValueAtTime(0.0001, now + duration);

  const voices = [
    { type: "square", base: 1800, depth: 900, rate: 3.2, level: 0.9 },
    { type: "sawtooth", base: 2200, depth: 700, rate: 3.2, level: 0.75 },
    { type: "square", base: 2700, depth: 500, rate: 4.0, level: 0.65 },
    { type: "triangle", base: 900, depth: 400, rate: 2.0, level: 0.5 },
  ];

  for (const v of voices) {
    const osc = ctx.createOscillator();
    const g = ctx.createGain();
    const lfo = ctx.createOscillator();
    const lfoGain = ctx.createGain();
    osc.type = v.type;
    osc.frequency.setValueAtTime(v.base, now);
    lfo.type = "sine";
    lfo.frequency.setValueAtTime(v.rate, now);
    lfoGain.gain.setValueAtTime(v.depth, now);
    lfo.connect(lfoGain);
    lfoGain.connect(osc.frequency);
    g.gain.setValueAtTime(v.level, now);
    osc.connect(g);
    g.connect(pulse);
    osc.start(now);
    lfo.start(now);
    osc.stop(now + duration + 0.05);
    lfo.stop(now + duration + 0.05);
    sirenNodes.push(osc, lfo);
  }

  // Extra piercing chirp bursts every second
  for (let b = 0; b < 8; b++) {
    const t0 = now + b * 1.0;
    const chirp = ctx.createOscillator();
    const cg = ctx.createGain();
    chirp.type = "square";
    chirp.frequency.setValueAtTime(3200, t0);
    chirp.frequency.exponentialRampToValueAtTime(1200, t0 + 0.35);
    cg.gain.setValueAtTime(0.0001, t0);
    cg.gain.exponentialRampToValueAtTime(1.0, t0 + 0.02);
    cg.gain.exponentialRampToValueAtTime(0.0001, t0 + 0.4);
    chirp.connect(cg);
    cg.connect(drive);
    chirp.start(t0);
    chirp.stop(t0 + 0.42);
    sirenNodes.push(chirp);
  }

  if (navigator.vibrate) {
    try {
      navigator.vibrate([500, 100, 500, 100, 500, 100, 800, 100, 500, 100, 800]);
    } catch (_) {
      /* ignore */
    }
  }
}

function ensureNotifyPermission() {
  if (!("Notification" in window) || notifyPermissionAsked) return;
  notifyPermissionAsked = true;
  if (Notification.permission === "default") {
    Notification.requestPermission().catch(() => {});
  }
}

function maybeNotifyNewAlerts(nextAlerts) {
  if (!Array.isArray(nextAlerts)) return;
  if (knownAlertIds === null) {
    knownAlertIds = new Set(nextAlerts.map((a) => a.id));
    return;
  }

  const fresh = [];
  for (const a of nextAlerts) {
    if (knownAlertIds.has(a.id)) continue;
    knownAlertIds.add(a.id);
    fresh.push(a);
  }
  if (!fresh.length) return;

  // hypothermia·sound 는 Bridge 경고음으로 처리 (대시보드 사이렌 중복 방지)
  const forSiren = fresh.filter((a) => a.type !== "hypothermia" && a.type !== "sound");
  if (forSiren.length) playAlertSiren();

  if (!("Notification" in window) || Notification.permission !== "granted") return;

  for (const a of fresh) {
    const title = alertTypeLabel(a.type);
    const body =
      a.message ||
      (a.tempC != null ? `체온 ${Number(a.tempC).toFixed(1)}°C` : "구조 요청이 접수되었습니다.");
    try {
      const n = new Notification(title, {
        body,
        tag: `ocean-alert-${a.id}`,
        requireInteraction: true,
      });
      n.onclick = () => {
        window.focus();
        showView("alerts");
        n.close();
      };
    } catch (_) {
      /* ignore */
    }
  }
}

function renderAlerts() {
  $("alert-count").textContent = String(alerts.length);
  $("alert-dot").classList.toggle("hidden", alerts.length === 0);

  const latest = alerts[0];
  $("alert-preview").innerHTML = latest
    ? `<div class="alert-item"><strong>${alertTypeLabel(latest.type)}</strong> · ${smsLabel(latest.sms?.[0]?.status)}<br/><small>${new Date(latest.occurredAt).toLocaleString("ko-KR")}</small></div>`
    : "경고 없음";

  $("alert-list").innerHTML = alerts.length
    ? alerts
        .map((a) => {
          const sms = (a.sms || [])
            .map((r) => `${r.name || r.phone}: ${smsLabel(r.status)}`)
            .join(" · ");
          const temp =
            a.tempC != null && a.tempC !== ""
              ? ` · 체온 ${Number(a.tempC).toFixed(1)}°C`
              : "";
          return `<article class="alert-item"><div class="segment-card__head"><span class="segment-card__range">${alertTypeLabel(a.type)}</span><span class="segment-card__depth">${smsLabel(a.sms?.[0]?.status)}</span></div><p>${a.message || ""}</p><small>${new Date(a.occurredAt).toLocaleString("ko-KR")}${temp}${sms ? " · " + sms : ""}</small></article>`;
        })
        .join("")
    : "<p class='muted-note'>저장된 경고가 없습니다.</p>";
}

function renderHistory() {
  $("history-list").innerHTML = sessions.length
    ? sessions
        .map(
          (s) => `<button type="button" class="history-item ${s.id === currentSession()?.id ? "is-active" : ""}" data-id="${s.id}">
            <strong>${fmtDate(s.startedAt)}</strong>
            <span>${fmtInt(Math.round(s.distanceM))}m · ${fmtDuration(s.durationSec)} · ${s.status === "active" ? "진행" : "완료"}</span>
          </button>`
        )
        .join("")
    : "<p class='muted-note'>세션이 없습니다.</p>";

  $("history-list").querySelectorAll(".history-item").forEach((btn) => {
    btn.addEventListener("click", () => {
      selectedId = btn.dataset.id;
      renderAll();
      showView("home");
    });
  });
}

function fillSettings(force = false) {
  if (!profile) return;
  const settingsOpen = document.querySelector('.view[data-view="settings"]:not(.hidden)');
  // 설정 화면을 보는 동안 폴링이 C 입력을 덮어쓰지 않게 함
  if (!force && settingsOpen) return;

  const form = $("profile-form");
  form.name.value = profile.name;
  form.heightCm.value = profile.heightCm;
  form.efficiencyC.value = profile.efficiencyC ?? profile.strokeK;
  updateSettingsPreview();

  const c = profile.emergencyContacts || [];
  const cf = $("contacts-form");
  cf.c1name.value = c[0]?.name || "";
  cf.c1phone.value = c[0]?.phone || "";
  cf.c2name.value = c[1]?.name || "";
  cf.c2phone.value = c[1]?.phone || "";
  cf.c3name.value = c[2]?.name || "";
  cf.c3phone.value = c[2]?.phone || "";
}

function efficiencyMeta(c) {
  const n = Number(c);
  if (!Number.isFinite(n) || n <= 0) {
    return { level: "", label: "—" };
  }
  if (n < 0.55) return { level: "beginner", label: "초급~일반인 (0.50~0.55)" };
  if (n < 0.7) return { level: "intermediate", label: "중급자 Green Zone (0.55~0.70)" };
  return { level: "elite", label: "엘리트 선수 (0.70+)" };
}

function syncEfficiencyButtons(c) {
  const { level } = efficiencyMeta(c);
  document.querySelectorAll(".efficiency-btn").forEach((btn) => {
    btn.classList.toggle("is-active", btn.dataset.level === level);
  });
}

function estimateArmSpanCm(heightCm) {
  const h = Number(heightCm);
  if (!Number.isFinite(h) || h <= 0) return 0;
  return Math.round(h * 10) / 10;
}

function updateSettingsPreview() {
  const form = $("profile-form");
  if (!form) return;
  const heightCm = Number(form.heightCm.value);
  const armCm = estimateArmSpanCm(heightCm);
  const c = Number(form.efficiencyC.value);
  const meta = efficiencyMeta(c);
  $("settings-level").textContent = meta.label;

  if (armCm > 0) {
    $("settings-arm-span").textContent =
      `양팔 길이(추정) ${armCm} cm · Arm Span ≈ 키`;
  } else {
    $("settings-arm-span").textContent = "양팔 길이(추정) — · Arm Span ≈ 키";
  }

  if (armCm > 0 && Number.isFinite(c) && c > 0) {
    const sl = Math.round((armCm / 100) * c * 1000) / 1000;
    $("settings-stroke").textContent =
      `SL = ${armCm / 100}m(≈키) × ${c} = ${sl} m`;
  } else {
    $("settings-stroke").textContent = "SL = Arm Span(≈키) × C";
  }
  syncEfficiencyButtons(c);
}

function renderAll() {
  renderClock();
  renderHome();
  renderPath();
  renderAlerts();
  renderHistory();
  fillSettings();
}

function showView(name) {
  document.querySelectorAll(".view").forEach((el) => {
    el.classList.toggle("hidden", el.dataset.view !== name);
  });
  document.querySelectorAll(".tab-bar__item").forEach((el) => {
    el.classList.toggle("tab-bar__item--active", el.dataset.tab === name);
  });
  if (name === "settings") fillSettings(true);
}

async function refresh() {
  try {
    const [p, s, a, health] = await Promise.all([
      api("/api/profile"),
      api("/api/sessions"),
      api("/api/alerts"),
      api("/api/health"),
    ]);
    profile = p;
    sessions = s;
    maybeNotifyNewAlerts(a);
    alerts = a;
    $("connect-label").textContent = health.ok
      ? "Arduino Uno + HC-06 · 서버 연결됨"
      : "서버 오류";
    $("connect-banner").classList.toggle("is-off", !health.ok);
    $("connect-sync").textContent = health.db ? "MongoDB" : "DB 없음";
    renderAll();
  } catch (err) {
    $("connect-label").textContent = "서버 연결 실패";
    $("connect-banner").classList.add("is-off");
    $("connect-sync").textContent = err.message;
  }
}

document.querySelectorAll(".tab-bar__item").forEach((btn) => {
  btn.addEventListener("click", () => showView(btn.dataset.tab));
});

$("btn-alerts").addEventListener("click", () => showView("alerts"));
$("btn-refresh").addEventListener("click", refresh);

$("btn-end-all-records")?.addEventListener("click", async () => {
  const status = $("end-all-status");
  const btn = $("btn-end-all-records");
  btn.disabled = true;
  if (status) status.textContent = "종료 중…";
  try {
    const [imuRes, sessRes] = await Promise.all([
      fetch("/api/imu/recordings/end-all", { method: "POST" }),
      fetch("/api/sessions/end-all", { method: "POST" }),
    ]);
    const imu = await imuRes.json().catch(() => ({}));
    const sess = await sessRes.json().catch(() => ({}));
    if (!imuRes.ok) throw new Error(imu.error || "IMU 종료 실패");
    if (!sessRes.ok) throw new Error(sess.error || "세션 종료 실패");
    if (status) {
      status.textContent = `종료 완료 · IMU ${imu.ended || 0}건 · 세션 ${sess.ended || 0}건`;
    }
    await refresh();
  } catch (err) {
    if (status) status.textContent = `실패: ${err.message}`;
  } finally {
    btn.disabled = false;
  }
});

$("profile-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const f = e.target;
  profile = await api("/api/profile", {
    method: "PUT",
    body: JSON.stringify({
      name: f.name.value,
      heightCm: Number(f.heightCm.value),
      efficiencyC: Number(f.efficiencyC.value),
    }),
  });
  await refresh();
  fillSettings(true);
});

$("profile-form").addEventListener("input", updateSettingsPreview);

document.querySelectorAll(".efficiency-btn").forEach((btn) => {
  btn.addEventListener("click", (e) => {
    e.preventDefault();
    const form = $("profile-form");
    const c = Number(btn.dataset.c);
    form.efficiencyC.value = String(c);
    updateSettingsPreview();
  });
});

$("contacts-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const f = e.target;
  const emergencyContacts = [
    { name: f.c1name.value, phone: f.c1phone.value },
    { name: f.c2name.value, phone: f.c2phone.value },
    { name: f.c3name.value, phone: f.c3phone.value },
  ].filter((c) => c.phone);
  profile = await api("/api/profile", {
    method: "PUT",
    body: JSON.stringify({ emergencyContacts }),
  });
  fillSettings();
});

refresh();
ensureNotifyPermission();
document.addEventListener("pointerdown", () => {
  ensureAudioCtx();
});
$("btn-test-siren")?.addEventListener("click", () => {
  ensureAudioCtx();
  playAlertSiren();
});
setInterval(refresh, 1000);
setInterval(renderClock, 1000);
