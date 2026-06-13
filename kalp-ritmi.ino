#include <WiFi.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <UniversalTelegramBot.h>
#include <ArduinoJson.h>

// ======= WiFi Ayarları =======
const char* ssid     = "Mervoş";
const char* password = "merve1234";

// ======= ThingSpeak Ayarları =======
const char* apiKey   = "1C4FH7LTFL06B9O0";
const char* tsServer = "http://184.106.153.149/update";

// ======= Telegram Ayarları =======
#define BOT_TOKEN "8889776951:AAHqK0ddJqBeHaAnysMXL6SINs3s3pAi1pg" 
#define CHAT_ID   "6855396425"   

WiFiClientSecure client;
UniversalTelegramBot bot(BOT_TOKEN, client);

unsigned long lastTelegramCheck = 0;
const unsigned long telegramCheckInterval = 3000; // Telegram kontrolünü 3 saniyeye çıkardık (Kararlılık için)
bool kritikUyarisiGonderildi = false; 

WebServer server(80);

// ======= ECG Pinleri =======
const int ECG_PIN  = 4;
const int LO_PLUS  = 5;
const int LO_MINUS = 6;

#define SAMPLE_SIZE 200
int samples[SAMPLE_SIZE];
int sampleIndex = 0;
bool bufferReady = false;

#define BPM_BUFFER_SIZE 8
int bpmBuffer[BPM_BUFFER_SIZE];
int bpmIdx = 0;
bool bpmFull = false;
int bpm = 0;

unsigned long lastPeakTime = 0;
bool wasAbove = false;
unsigned long lastPrint = 0;
unsigned long lastUpload = 0;
bool justUploaded = false;

// ======= Telegram Gelen Mesajları Yönet =======
void handleNewMessages(int numNewMessages) {
  for (int i = 0; i < numNewMessages; i++) {
    String chat_id = String(bot.messages[i].chat_id);
    if (chat_id != CHAT_ID) continue;
    
    String text = bot.messages[i].text;
    String from_name = bot.messages[i].from_name;

    if (text == "/start") {
      bot.sendMessage(chat_id, "Merhaba " + from_name + ",\nSistem Aktif!\n/nabiz yazarak kontrol edebilirsin.", "");
    }
    if (text == "/nabiz") {
      String mesaj = "Anlık Nabız: " + String(bpm) + " BPM\n";
      mesaj += (bpm < 50) ? "🚨 DURUM: KRİTİK!" : "🟢 Durum: Normal";
      bot.sendMessage(chat_id, mesaj, "");
    }
  }
}

// ======= ThingSpeak Veri Gönder =======
void sendToThingSpeak(int ecgVal, int bpmVal) {
  if (WiFi.status() != WL_CONNECTED) return;

  int durum = (bpmVal > 0 && bpmVal < 50) ? 1 : 0;
  HTTPClient http;
  http.setTimeout(5000);

  String url = String(tsServer) + "?api_key=" + apiKey + "&field1=" + String(bpmVal) + "&field2=" + String(ecgVal) + "&field3=" + String(durum);
  http.begin(url);
  int httpCode = http.GET();
  http.end();
}

// ======= Web Arayüzü =======
const char* htmlPage = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
  <meta charset="UTF-8">
  <meta name="viewport" content="width=device-width, initial-scale=1">
  <title>Kalp Ritmi</title>
  <style>
    * { margin:0; padding:0; box-sizing:border-box; }
    body { background:#0a0a0a; color:white; font-family:Arial,sans-serif; display:flex; flex-direction:column; align-items:center; min-height:100vh; padding:20px; transition: border-top 0.5s; border-top: 8px solid #00ff88; }
    h1 { margin:20px 0 10px; font-size:24px; color:#ff4444; }
    .bpm-box { background:#1a1a1a; border:2px solid #00ff88; border-radius:20px; padding:30px 60px; margin:20px 0; text-align:center; transition: border-color 0.5s; }
    .bpm-number { font-size:96px; font-weight:bold; color:#ff4444; line-height:1; }
    .bpm-label { font-size:20px; color:#aaa; margin-top:8px; }
    .status { font-size:14px; color:#888; margin:10px 0; }
    .cloud { font-size:13px; color:#44aaff; margin:5px 0; }
    .alert-box { font-size:16px; font-weight:bold; padding:10px 30px; border-radius:12px; margin:10px 0; transition: all 0.5s; }
    .alert-normal  { background:#003300; color:#00ff88; border:2px solid #00ff88; }
    .alert-kritik  { background:#330000; color:#ff4444; border:2px solid #ff4444; animation:yanip-sone 0.8s infinite; }
    @keyframes yanip-sone { 0%,100%{opacity:1} 50%{opacity:0.3} }
    .indicator { width:60px; height:60px; border-radius:50%; margin:10px auto; transition: background 0.5s, box-shadow 0.5s; }
    .ind-yesil   { background:#00ff88; box-shadow:0 0 20px #00ff88; }
    .ind-kirmizi { background:#ff4444; box-shadow:0 0 20px #ff4444; animation:yanip-sone 0.8s infinite; }
    canvas { background:#111; border-radius:12px; width:100%; max-width:600px; height:200px; margin:10px 0; }
  </style>
</head>
<body>
  <h1>❤️ Kalp Ritmi Monitörü</h1>
  <div class="indicator ind-yesil" id="indicator"></div>
  <div class="bpm-box" id="bpmBox">
    <div class="bpm-number" id="bpmVal">--</div>
    <div class="bpm-label">BPM</div>
  </div>
  <div class="alert-box alert-normal" id="alertBox">🟢 Nabız Normal</div>
  <div class="status" id="status">Bağlanıyor...</div>
  <div class="cloud" id="cloud">☁️ ThingSpeak: Bekleniyor...</div>
  <canvas id="ecgCanvas"></canvas>

  <script>
    const canvas = document.getElementById('ecgCanvas');
    const ctx = canvas.getContext('2d');
    canvas.width = canvas.offsetWidth;
    canvas.height = 200;
    let ecgData = [];
    const maxPoints = 150;
    let uploadCount = 0;

    function drawECG(isKritik) {
      ctx.clearRect(0, 0, canvas.width, canvas.height);
      ctx.fillStyle = '#111';
      ctx.fillRect(0, 0, canvas.width, canvas.height);
      if (ecgData.length < 2) return;
      ctx.beginPath();
      ctx.strokeStyle = isKritik ? '#ff4444' : '#00ff88';
      ctx.lineWidth = 2;
      const step = canvas.width / maxPoints;
      const mid = canvas.height / 2;
      const scale = canvas.height / 500;
      for (let i = 0; i < ecgData.length; i++) {
        const x = i * step;
        const y = mid - (ecgData[i] - 180) * scale;
        i === 0 ? ctx.moveTo(x, y) : ctx.lineTo(x, y);
      }
      ctx.stroke();
    }

    async function fetchData() {
      try {
        const res = await fetch('/data');
        const d = await res.json();
        const bpmVal = d.bpm;
        const isKritik = bpmVal > 0 && bpmVal < 50;

        document.getElementById('bpmVal').textContent = bpmVal > 0 ? bpmVal : '--';
        document.getElementById('status').textContent = bpmVal > 0 ? '✅ Ölçüm yapılıyor' : '⚠️ Sinyal bekleniyor...';

        const indicator = document.getElementById('indicator');
        const alertBox  = document.getElementById('alertBox');
        const bpmBox    = document.getElementById('bpmBox');

        if (isKritik) {
          indicator.className = 'indicator ind-kirmizi';
          alertBox.className  = 'alert-box alert-kritik';
          alertBox.textContent = '🔴 UYARI: Nabız 50 BPM Altında!';
          document.body.style.borderTop = '8px solid #ff4444';
          bpmBox.style.borderColor = '#ff4444';
        } else if (bpmVal >= 50) {
          indicator.className = 'indicator ind-yesil';
          alertBox.className  = 'alert-box alert-normal';
          alertBox.textContent = '🟢 Nabız Normal';
          document.body.style.borderTop = '8px solid #00ff88';
          bpmBox.style.borderColor = '#00ff88';
        }

        if (d.uploaded) {
          uploadCount++;
          document.getElementById('cloud').textContent = '☁️ ThingSpeak: ' + uploadCount + ' kayıt gönderildi';
        }

        ecgData.push(d.ecg);
        if (ecgData.length > maxPoints) ecgData.shift();
        drawECG(isKritik);

      } catch(e) {
        document.getElementById('status').textContent = '❌ Bağlantı kesildi';
      }
    }

    setInterval(fetchData, 50);
  </script>
</body>
</html>
)rawliteral";


void handleRoot() { server.send(200, "text/html", htmlPage); }
void handleData() {
  int raw = analogRead(ECG_PIN);
  String json = "{\"ecg\":" + String(raw) + ",\"bpm\":" + String(bpm) + "}";
  server.send(200, "application/json", json);
}

void setup() {
  Serial.begin(115200);
  delay(1000); // İşlemcinin kendine gelmesi için kritik bekleme süresi
  
  pinMode(LO_PLUS,  INPUT_PULLDOWN);
  pinMode(LO_MINUS, INPUT_PULLDOWN);
  analogReadResolution(12);
  analogSetAttenuation(ADC_11db);

  // KİLİTLENMEYE SEBEP OLAN SABİT IP AYARLARINI SİLDİK (Otomatik IP alacak)
  Serial.println("\nWiFi Baglaniyor...");
  WiFi.begin(ssid, password);
  
  int counter = 0;
  while (WiFi.status() != WL_CONNECTED && counter < 30) {
    delay(500);
    Serial.print(".");
    counter++;
  }
  
  if(WiFi.status() == WL_CONNECTED) {
    Serial.println("\nWiFi Baglandi!");
    Serial.print("IP Adresi: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("\nWiFi Baglanamadi! Reset atiliyor...");
    ESP.restart(); // Bağlanamazsa kilitlenme yerine akıllıca reset atar
  }

  client.setHandshakeTimeout(5000); 
  client.setInsecure();

  server.on("/", handleRoot);
  server.on("/data", handleData);
  server.begin();
  Serial.println("Web Sunucu Baslatildi.");
  
  bot.sendMessage(CHAT_ID, "🚀 ESP32-S3 Sistemi Basariyla Baslatildi!", "");
}

void loop() {
  server.handleClient();

  if (digitalRead(LO_PLUS) == HIGH || digitalRead(LO_MINUS) == HIGH) {
    bpm = 0;
    delay(5);
    return;
  }

  int raw = analogRead(ECG_PIN);
  unsigned long now = millis();

  samples[sampleIndex] = raw;
  sampleIndex = (sampleIndex + 1) % SAMPLE_SIZE;
  if (sampleIndex == 0) bufferReady = true;

  if (!bufferReady) { delay(5); return; }

  int mn = 4095, mx = 0;
  for (int i = 0; i < SAMPLE_SIZE; i++) {
    if (samples[i] < mn) mn = samples[i];
    if (samples[i] > mx) mx = samples[i];
  }

  int range = mx - mn;
  if (range < 20) { delay(5); return; }

  int threshold = mn + range * 0.6;
  bool isAbove = (raw > threshold);

  if (wasAbove && !isAbove) {
    unsigned long interval = now - lastPeakTime;
    if (interval > 500 && interval < 1500) {
      int instant = 60000 / interval;
      if (instant >= 40 && instant <= 170) {
        bpmBuffer[bpmIdx] = instant;
        bpmIdx = (bpmIdx + 1) % BPM_BUFFER_SIZE;
        if (bpmIdx == 0) bpmFull = true;
        int count = bpmFull ? BPM_BUFFER_SIZE : bpmIdx;
        long sum = 0;
        for (int i = 0; i < count; i++) sum += bpmBuffer[i];
        bpm = sum / count;
      }
    }
    lastPeakTime = now;
  }
  wasAbove = isAbove;

  // Telegram Kritik Uyarı
  if (bpm > 0 && bpm < 50) {
    if (!kritikUyarisiGonderildi) {
      bot.sendMessage(CHAT_ID, "🚨 ACİL UYARI! Nabiz duştü: " + String(bpm) + " BPM", "");
      kritikUyarisiGonderildi = true;
    }
  } else if (bpm >= 50) {
    kritikUyarisiGonderildi = false;
  }

  // Telegram Mesaj Kontrolü
  if (now - lastTelegramCheck > telegramCheckInterval) {
    int numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    while (numNewMessages) {
      handleNewMessages(numNewMessages);
      numNewMessages = bot.getUpdates(bot.last_message_received + 1);
    }
    lastTelegramCheck = now;
  }

  // ThingSpeak Gönderim (20 sn)
  if (now - lastUpload >= 20000 && bpm > 0) {
    sendToThingSpeak(raw, bpm);
    lastUpload = now;
  }

  if (now - lastPrint > 2000) {
    Serial.print("BPM: "); Serial.println(bpm);
    lastPrint = now;
  }

  delay(5);
}
