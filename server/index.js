const path = require("path");
const express = require("express");
const cors = require("cors");
const mongoose = require("mongoose");
const sessionRoutes = require("./routes/sessions");
const profileRoutes = require("./routes/profile");
const alertRoutes = require("./routes/alerts");
const imuRoutes = require("./routes/imu");
const { seed } = require("./seed");
const { hasAtlasConfig, mongoUri, mongoLogLabel } = require("./db");

const app = express();
const PORT = Number(process.env.PORT) || 3000;

app.use(cors());
app.use(express.json({ limit: "512kb" }));
app.use(express.static(path.join(__dirname, "..", "public")));

function isAborted(err) {
  return (
    err?.type === "request.aborted" ||
    err?.code === "ECONNABORTED" ||
    err?.code === "ECONNRESET"
  );
}

app.get("/api/health", (_req, res) => {
  res.json({ ok: true, db: mongoose.connection.readyState === 1 });
});

app.use("/api/sessions", sessionRoutes);
app.use("/api/profile", profileRoutes);
app.use("/api/alerts", alertRoutes);
app.use("/api/imu", imuRoutes);

app.use((err, _req, res, _next) => {
  if (isAborted(err)) {
    if (!res.headersSent) res.status(400).end();
    return;
  }
  console.error(err);
  if (res.headersSent) return;
  res.status(500).json({ error: err.message || "server error" });
});

async function connectDb() {
  const uri = mongoUri();
  const atlas = hasAtlasConfig();

  mongoose.connection.on("error", (err) => {
    console.warn("MongoDB error:", err.message);
  });

  try {
    await mongoose.connect(uri, {
      serverSelectionTimeoutMS: atlas ? 20000 : 2000,
      // Some networks/Node builds fail Atlas TLS over IPv6 (alert 80).
      family: 4,
    });
    console.log("Connected:", mongoLogLabel(uri));
    return;
  } catch (err) {
    if (atlas) {
      console.warn("MongoDB Atlas 연결 실패, in-memory DB로 대체:", err.message);
    } else {
      console.warn("로컬 MongoDB 없음, in-memory DB로 기동:", err.message);
    }
  }

  const { MongoMemoryServer } = require("mongodb-memory-server");
  const mem = await MongoMemoryServer.create();
  await mongoose.connect(mem.getUri("ocean_pedometer"), { family: 4 });
  console.log("MongoDB: in-memory (mongodb-memory-server)");
}

async function start() {
  await connectDb();
  try {
    await seed();
  } catch (err) {
    console.warn("Seed failed (continuing):", err.message);
  }
  app.listen(PORT, "0.0.0.0", () => {
    console.log(`바다 만보기 대시보드 http://localhost:${PORT}`);
  });
}

start().catch((err) => {
  console.error("Failed to start:", err.message);
  process.exit(1);
});
