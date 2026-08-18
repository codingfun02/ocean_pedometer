const crypto = require("crypto");

function digits(phone) {
  return String(phone || "").replace(/\D/g, "");
}

async function sendSms(to, text) {
  const provider = (process.env.SMS_PROVIDER || "solapi").toLowerCase();
  const solapiReady = process.env.SOLAPI_API_KEY && process.env.SOLAPI_API_SECRET && process.env.SOLAPI_SENDER;
  const twilioReady =
    process.env.TWILIO_ACCOUNT_SID && process.env.TWILIO_AUTH_TOKEN && process.env.TWILIO_FROM;

  if (provider === "twilio" && twilioReady) {
    return sendTwilio(to, text);
  }
  if (solapiReady) {
    return sendSolapi(to, text);
  }
  if (twilioReady) {
    return sendTwilio(to, text);
  }

  console.log(`[SMS mock] → ${to}: ${text}`);
  return { status: "mocked", provider: "mock" };
}

async function sendSolapi(to, text) {
  const apiKey = process.env.SOLAPI_API_KEY;
  const apiSecret = process.env.SOLAPI_API_SECRET;
  const date = new Date().toISOString();
  const salt = crypto.randomBytes(16).toString("hex");
  const signature = crypto.createHmac("sha256", apiSecret).update(date + salt).digest("hex");

  const res = await fetch("https://api.solapi.com/messages/v4/send", {
    method: "POST",
    headers: {
      "Content-Type": "application/json",
      Authorization: `HMAC-SHA256 apiKey=${apiKey}, date=${date}, salt=${salt}, signature=${signature}`,
    },
    body: JSON.stringify({
      message: {
        to: digits(to),
        from: digits(process.env.SOLAPI_SENDER),
        text,
      },
    }),
  });

  if (!res.ok) {
    const body = await res.text();
    throw new Error(`Solapi ${res.status}: ${body}`);
  }

  return { status: "sent", provider: "solapi" };
}

async function sendTwilio(to, text) {
  const sid = process.env.TWILIO_ACCOUNT_SID;
  const token = process.env.TWILIO_AUTH_TOKEN;
  const url = `https://api.twilio.com/2010-04-01/Accounts/${sid}/Messages.json`;
  const params = new URLSearchParams({
    To: to.startsWith("+") ? to : `+82${digits(to).replace(/^0/, "")}`,
    From: process.env.TWILIO_FROM,
    Body: text,
  });

  const res = await fetch(url, {
    method: "POST",
    headers: {
      Authorization: "Basic " + Buffer.from(`${sid}:${token}`).toString("base64"),
      "Content-Type": "application/x-www-form-urlencoded",
    },
    body: params,
  });

  if (!res.ok) {
    const body = await res.text();
    throw new Error(`Twilio ${res.status}: ${body}`);
  }

  return { status: "sent", provider: "twilio" };
}

async function notifyContacts(contacts, text) {
  const list = Array.isArray(contacts) ? contacts : [];
  const results = [];

  for (const contact of list) {
    try {
      const sent = await sendSms(contact.phone, text);
      results.push({
        phone: contact.phone,
        name: contact.name,
        status: sent.status,
        provider: sent.provider,
      });
    } catch (err) {
      console.error("SMS failed", contact.phone, err.message);
      results.push({
        phone: contact.phone,
        name: contact.name,
        status: "failed",
        provider: process.env.SMS_PROVIDER || "unknown",
        error: err.message,
      });
    }
  }

  return results;
}

module.exports = { sendSms, notifyContacts };
