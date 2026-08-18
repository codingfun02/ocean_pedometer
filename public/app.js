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
  $("clock").textContent = new Date().toLocaleTimeString("ko-KR", {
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
    $("body-arm").innerHTML = `${p.armLengthCm}<small>cm</small>`;
    $("stroke-length").innerHTML = `${p.strokeLengthM}<small>m</small>`;
    $("stroke-formula").textContent = p.formula;
  }

  if (!s) {
    $("hero-distance").innerHTML = `0<small>m</small>`;
    $("hero-sub").textContent = "세션 없음";
    $("hero-time").textContent = "0:00";
    $("metric-strokes").textContent = "0";
    $("metric-pace").textContent = "—";
    $("header-date").textContent = "기록 없음";
    return;
  }

  $("hero-distance").innerHTML = `${fmtInt(Math.round(s.distanceM))}<small>m</small>`;
  $("hero-sub").textContent = `스트로크 ${fmtInt(s.strokeCount)} × ${s.strokeLengthM}m`;
  $("hero-time").textContent = fmtDuration(s.durationSec);
  $("metric-strokes").textContent = fmtInt(s.strokeCount);
  $("metric-pace").textContent = s.pacePer100m || "—";
  $("header-date").textContent = fmtDate(s.startedAt);
  $("detail-start").textContent = fmtTime(s.startedAt);
  $("detail-end").textContent = s.endedAt ? fmtTime(s.endedAt) : "진행 중";
  $("detail-status").textContent = s.status === "active" ? "수영 중" : "완료";
  $("detail-device").textContent = s.deviceId;
  $("detail-temp").textContent = s.tempC != null ? `${s.tempC} °C` : "—";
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

function renderAlerts() {
  $("alert-count").textContent = String(alerts.length);
  $("alert-dot").classList.toggle("hidden", alerts.length === 0);

  const latest = alerts[0];
  $("alert-preview").innerHTML = latest
    ? `<div class="alert-item"><strong>${latest.type}</strong> · ${smsLabel(latest.sms?.[0]?.status)}<br/><small>${new Date(latest.occurredAt).toLocaleString("ko-KR")}</small></div>`
    : "경고 없음";

  $("alert-list").innerHTML = alerts.length
    ? alerts
        .map((a) => {
          const sms = (a.sms || [])
            .map((r) => `${r.name || r.phone}: ${smsLabel(r.status)}`)
            .join(" · ");
          return `<article class="alert-item"><div class="segment-card__head"><span class="segment-card__range">${a.type}</span><span class="segment-card__depth">${smsLabel(a.sms?.[0]?.status)}</span></div><p>${a.message || ""}</p><small>${new Date(a.occurredAt).toLocaleString("ko-KR")}${sms ? " · " + sms : ""}</small></article>`;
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

function fillSettings() {
  if (!profile) return;
  const form = $("profile-form");
  form.name.value = profile.name;
  form.heightCm.value = profile.heightCm;
  form.armLengthCm.value = profile.armLengthCm;
  form.strokeK.value = profile.strokeK;
  $("settings-stroke").textContent = `스트로크 길이 ${profile.strokeLengthM} m (${profile.formula})`;

  const c = profile.emergencyContacts || [];
  const cf = $("contacts-form");
  cf.c1name.value = c[0]?.name || "";
  cf.c1phone.value = c[0]?.phone || "";
  cf.c2name.value = c[1]?.name || "";
  cf.c2phone.value = c[1]?.phone || "";
  cf.c3name.value = c[2]?.name || "";
  cf.c3phone.value = c[2]?.phone || "";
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
    alerts = a;
    $("connect-label").textContent = health.ok
      ? "Arduino Nano WiFi · 서버 연결됨"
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

$("profile-form").addEventListener("submit", async (e) => {
  e.preventDefault();
  const f = e.target;
  profile = await api("/api/profile", {
    method: "PUT",
    body: JSON.stringify({
      name: f.name.value,
      heightCm: Number(f.heightCm.value),
      armLengthCm: Number(f.armLengthCm.value),
      strokeK: Number(f.strokeK.value),
    }),
  });
  await refresh();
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
setInterval(refresh, 4000);
setInterval(renderClock, 1000);
