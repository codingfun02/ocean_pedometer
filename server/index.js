const path = require("path");
const express = require("express");
const cors = require("cors");
const mongoose = require("mongoose");
const sessionRoutes = require("./routes/sessions");
const profileRoutes = require("./routes/profile");
const alertRoutes = require("./routes/alerts");
const { seed } = require("./seed");
const { hasAtlasConfig, mongoUri, mongoLogLabel } = require("./db");

const app = express();
const PORT = Number(process.env.PORT) || 3000;

app.use(cors());
app.use(express.json({ limit: "256kb" }));
app.use(express.static(path.join(__dirname, "..", "public")));

app.get("/api/health", (_req, res) => {
  res.json({ ok: true, db: mongoose.connection.readyState === 1 });
});

app.use("/api/sessions", sessionRoutes);
app.use("/api/profile", profileRoutes);
app.use("/api/alerts", alertRoutes);

app.use((err, _req, res, _next) => {
  console.error(err);
  res.status(500).json({ error: err.message || "server error" });
});

async function connectDb() {
  const uri = mongoUri();
  const atlas = hasAtlasConfig();

  try {
    await mongoose.connect(uri, {
      serverSelectionTimeoutMS: atlas ? 15000 : 2000,
    });
    console.log("Connected:", mongoLogLabel(uri));
    return;
  } catch (err) {
    if (atlas) {
      console.error("MongoDB Atlas 연결 실패:", err.message);
      throw err;
    }
    console.warn("로컬 MongoDB 없음, 메모리 DB로 기동:", err.message);
  }

  const { MongoMemoryServer } = require("mongodb-memory-server");
  const mem = await MongoMemoryServer.create();
  await mongoose.connect(mem.getUri("ocean_pedometer"));
  console.log("MongoDB: in-memory (mongodb-memory-server)");
}

async function start() {
  await connectDb();
  await seed();
  app.listen(PORT, "0.0.0.0", () => {
    console.log(`바다 만보기 대시보드 http://localhost:${PORT}`);
  });
}

start().catch((err) => {
  console.error("Failed to start:", err.message);
  process.exit(1);
});
