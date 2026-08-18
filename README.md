# 바다 만보기 대시보드

Arduino Nano WiFi(MPU9250)에서 HTTP로 올린 수영 세션을 Node.js + MongoDB 대시보드에서 보고, 사운드 SOS 시 가족에게 문자를 보냅니다.

## 실행

이 컴퓨터에서 서버를 돌립니다. MongoDB는 Atlas(`atlas-credentials.env`)를 사용합니다.

```bash
npm install
npm start
```

브라우저: [http://localhost:3000](http://localhost:3000)

연결 문자열은 **`atlas-credentials.env`의 `MONGODB_URI`** 에 넣습니다. 사용자 이름·비밀번호는 같은 파일의 `MONGODB_USERNAME`, `MONGODB_PASSWORD`입니다. 이 파일은 Git에 올리지 않습니다.

아두이노는 같은 WiFi의 `http://<이 PC IP>:3000` 으로 POST합니다. 헤더와 JSON은 [arduino/PROTOCOL.md](arduino/PROTOCOL.md), 스케치는 [arduino/ocean_pedometer.ino](arduino/ocean_pedometer.ino).

`atlas-credentials.env`가 없으면 로컬 MongoDB, 그것도 없으면 in-memory MongoDB로 기동합니다.

## 거리

`스트로크 길이(m) = 팔 길이(m) × 0.82 × k`  
`이동 거리 = 스트로크 수 × 스트로크 길이`

설정 화면에서 키·팔 길이·k를 바꿀 수 있습니다. Simpson 적분 좌표는 경로 스케치용입니다.

## SMS

`.env`에 Solapi(`SOLAPI_API_KEY`, `SOLAPI_API_SECRET`, `SOLAPI_SENDER`) 또는 Twilio를 넣습니다. 키가 없으면 문자는 콘솔 목업으로 남고, 대시보드 경고에는 **목업 발송**으로 표시됩니다.

## API

| 메서드 | 경로 | 용도 |
| --- | --- | --- |
| POST | `/api/sessions` | 세션 시작 (장치) |
| POST | `/api/sessions/:id/telemetry` | 스트로크·경로 요약 |
| PATCH | `/api/sessions/:id/end` | 세션 종료 |
| POST | `/api/alerts` | SOS → SMS |
| GET | `/api/sessions` | 대시보드 목록 |
| GET/PUT | `/api/profile` | 신체 데이터·연락처 |
