/*
  مشروع: نظام الإنذار المبكر من مخاطر الحرائق
  الوحدة: ESP32 DevKitC + DHT22 + MQ-2

  الوظائف:
  - قراءة DHT22 وMQ-2 كل READ_INTERVAL_MS، والقيمة الافتراضية ثانيتان.
  - الحصول على التاريخ والوقت من NTP عند توفر Wi-Fi.
  - إرسال JSON إلى خادم Python باستخدام HTTP POST.
  - إعادة الاتصال تلقائياً عند انقطاع Wi-Fi.
  - عدم إيقاف جدولة القراءة أثناء انقطاع الشبكة.
  - تخزين القراءات غير المرسلة مؤقتاً في LittleFS، ثم إرسالها لاحقاً.
  - تسجيل حالة المستشعر والشبكة والإرسال في Serial Monitor.

  المكتبات:
  1) DHT sensor library by Adafruit
  2) Adafruit Unified Sensor
  3) WiFi.h وHTTPClient.h وLittleFS.h وtime.h مدمجة مع ESP32 Arduino Core

  ملاحظة:
  mq2_raw قراءة ADC خام وليست ppm. يجب معايرة MQ-2 إذا أريد تقدير تركيز غاز.
  هذا الكود ليس جهاز إنذار حريق معتمداً، ولا يثبت وجود حريق بمفرده.
*/

#include <WiFi.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <DHT.h>
#include <time.h>
#include <math.h>

// =========================== إعدادات المستخدم ===========================
const char* WIFI_SSID     = "YOUR_WIFI_SSID";
const char* WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";

// عنوان خادم Python الذي يشغل fire_ai_server.py.
// مثال: http://192.168.1.100:5000/api/sensors
const char* SERVER_URL = "http://192.168.1.100:5000/api/sensors";

// المنطقة الزمنية: +03:00 مثال. غيّرها حسب موقعك.
const long GMT_OFFSET_SEC      = 3L * 3600L;
const int  DAYLIGHT_OFFSET_SEC = 0;
const char* NTP_SERVER_1       = "pool.ntp.org";
const char* NTP_SERVER_2       = "time.nist.gov";

// التوصيلات.
#define DHT_PIN       4
#define DHT_TYPE      DHT22
const uint8_t MQ2_PIN = 34; // ADC1، مدخل تناظري فقط

// الفترات القابلة للتعديل.
const unsigned long READ_INTERVAL_MS       = 2000UL;  // قراءة كل ثانيتين
const unsigned long WIFI_RETRY_INTERVAL_MS = 10000UL; // إعادة المحاولة كل 10 ثوانٍ
const unsigned long NTP_RETRY_INTERVAL_MS  = 60000UL; // مزامنة الوقت كل دقيقة عند الحاجة
const uint16_t HTTP_TIMEOUT_MS             = 1200;    // لا تنتظر الخادم طويلاً

// التخزين المؤقت للقراءات التي تعذر إرسالها.
const char* QUEUE_FILE = "/pending.ndjson";
const char* TEMP_FILE  = "/pending.tmp";
const uint8_t MAX_QUEUE_SEND_PER_LOOP = 3;

// مواصفات ADC التقريبية. لا تستخدم voltage_v كقياس معاير لـ MQ-2.
const float ADC_FULL_SCALE_V = 3.3f;
const float ADC_MAX_VALUE = 4095.0f;

DHT dht(DHT_PIN, DHT_TYPE);

unsigned long nextReadingAt = 0;
unsigned long lastWiFiAttemptAt = 0;
unsigned long lastNtpAttemptAt = 0;
uint32_t sequenceNumber = 0;
bool clockWasSynchronized = false;

// =========================== أدوات عامة ===========================
String twoDigits(int value) {
  return value < 10 ? "0" + String(value) : String(value);
}

bool isClockValid() {
  struct tm timeInfo;
  if (!getLocalTime(&timeInfo, 50)) return false;
  return (timeInfo.tm_year + 1900) >= 2024;
}

String timestampNow(bool& valid) {
  struct tm timeInfo;
  valid = getLocalTime(&timeInfo, 50) && ((timeInfo.tm_year + 1900) >= 2024);
  if (!valid) return "1970-01-01 00:00:00";

  return String(timeInfo.tm_year + 1900) + "-" +
         twoDigits(timeInfo.tm_mon + 1) + "-" +
         twoDigits(timeInfo.tm_mday) + " " +
         twoDigits(timeInfo.tm_hour) + ":" +
         twoDigits(timeInfo.tm_min) + ":" +
         twoDigits(timeInfo.tm_sec);
}

// =========================== الوقت وWi-Fi ===========================
void requestNtpSync() {
  if (WiFi.status() != WL_CONNECTED) return;
  if (millis() - lastNtpAttemptAt < NTP_RETRY_INTERVAL_MS && clockWasSynchronized) return;

  lastNtpAttemptAt = millis();
  configTime(GMT_OFFSET_SEC, DAYLIGHT_OFFSET_SEC, NTP_SERVER_1, NTP_SERVER_2);
  Serial.println("طلب مزامنة الوقت عبر NTP...");

  // انتظار قصير غير طويل؛ لا نوقف النظام لمدة كبيرة.
  for (uint8_t i = 0; i < 8; i++) {
    if (isClockValid()) {
      bool valid;
      Serial.println("الوقت مضبوط: " + timestampNow(valid));
      clockWasSynchronized = true;
      return;
    }
    delay(50);
  }
  Serial.println("لم تكتمل مزامنة الوقت؛ ستستمر القراءة.");
}

void startWifiIfNeeded() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - lastWiFiAttemptAt < WIFI_RETRY_INTERVAL_MS) return;

  lastWiFiAttemptAt = millis();
  Serial.println("محاولة إعادة الاتصال بشبكة Wi-Fi...");
  WiFi.disconnect(false, false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}

void maintainConnectivity() {
  startWifiIfNeeded();
  if (WiFi.status() == WL_CONNECTED && !clockWasSynchronized) requestNtpSync();
}

// =========================== LittleFS ===========================
size_t pendingCount() {
  if (!LittleFS.exists(QUEUE_FILE)) return 0;
  File file = LittleFS.open(QUEUE_FILE, FILE_READ);
  if (!file) return 0;

  size_t count = 0;
  while (file.available()) {
    String line = file.readStringUntil('\n');
    line.trim();
    if (line.length() > 0) count++;
  }
  file.close();
  return count;
}

bool appendPending(const String& json) {
  File file = LittleFS.open(QUEUE_FILE, FILE_APPEND);
  if (!file) {
    Serial.println("خطأ: تعذر فتح ملف القراءات المؤجلة.");
    return false;
  }
  file.println(json);
  file.close();
  return true;
}

bool removeFirstPending() {
  File source = LittleFS.open(QUEUE_FILE, FILE_READ);
  if (!source) return false;

  File temp = LittleFS.open(TEMP_FILE, FILE_WRITE);
  if (!temp) {
    source.close();
    return false;
  }

  // حذف أول سطر، لأنه أرسل بنجاح.
  source.readStringUntil('\n');
  while (source.available()) {
    String line = source.readStringUntil('\n');
    if (line.length() > 0) temp.println(line);
  }
  source.close();
  temp.close();

  LittleFS.remove(QUEUE_FILE);
  return LittleFS.rename(TEMP_FILE, QUEUE_FILE);
}

bool readFirstPending(String& line) {
  line = "";
  if (!LittleFS.exists(QUEUE_FILE)) return false;
  File file = LittleFS.open(QUEUE_FILE, FILE_READ);
  if (!file) return false;
  line = file.readStringUntil('\n');
  file.close();
  line.trim();
  return line.length() > 0;
}

// =========================== HTTP ===========================
bool postJson(const String& json, int& httpCode) {
  httpCode = -1;
  if (WiFi.status() != WL_CONNECTED) return false;

  WiFiClient client;
  HTTPClient http;
  http.setTimeout(HTTP_TIMEOUT_MS);

  if (!http.begin(client, SERVER_URL)) {
    httpCode = -2;
    return false;
  }

  http.addHeader("Content-Type", "application/json");
  http.addHeader("Accept", "application/json");
  http.addHeader("Connection", "close");
  httpCode = http.POST(json);
  http.end();

  return httpCode >= 200 && httpCode < 300;
}

void flushPending() {
  if (WiFi.status() != WL_CONNECTED) return;

  for (uint8_t i = 0; i < MAX_QUEUE_SEND_PER_LOOP; i++) {
    String line;
    if (!readFirstPending(line)) return;

    int httpCode;
    if (!postJson(line, httpCode)) {
      Serial.printf("فشل إرسال قراءة مؤجلة، HTTP=%d. ستتم إعادة المحاولة.\n", httpCode);
      return;
    }

    if (!removeFirstPending()) {
      Serial.println("تحذير: أُرسلت القراءة لكن تعذر حذفها من قائمة الانتظار.");
      return;
    }
    Serial.printf("تم إرسال قراءة مؤجلة، HTTP=%d، المتبقي=%u\n",
                  httpCode, (unsigned)pendingCount());
  }
}

// =========================== قراءة المستشعرات ===========================
String buildJson(float temperature, float humidity, bool dhtValid,
                 uint16_t mq2Raw, bool mq2Valid, float mq2Voltage,
                 const String& timestamp, bool timeValid) {
  sequenceNumber++;

  String json = "{";
  json += "\"device_id\":\"esp32-fire-node-01\",";
  json += "\"sequence\":" + String(sequenceNumber) + ",";
  json += "\"timestamp\":\"" + timestamp + "\",";
  json += "\"time_valid\":" + String(timeValid ? "true" : "false") + ",";
  json += "\"temperature_c\":" + String(temperature, 2) + ",";
  json += "\"humidity_percent\":" + String(humidity, 2) + ",";
  json += "\"mq2_raw\":" + String(mq2Raw) + ",";
  json += "\"voltage_v\":" + String(mq2Voltage, 3) + ",";
  json += "\"dht_valid\":" + String(dhtValid ? "true" : "false") + ",";
  json += "\"mq2_valid\":" + String(mq2Valid ? "true" : "false");
  json += "}";
  return json;
}

void takeReadingAndSend() {
  // DHT22 يحتاج تقريباً ثانيتين بين القياسات؛ لذلك الفترة الافتراضية 2000ms.
  float humidity = dht.readHumidity();
  float temperature = dht.readTemperature();
  bool dhtValid = !isnan(humidity) && !isnan(temperature) &&
                  humidity >= 0.0f && humidity <= 100.0f &&
                  temperature >= -40.0f && temperature <= 80.0f;

  if (!dhtValid) {
    humidity = -999.0f;
    temperature = -999.0f;
    Serial.println("تحذير: قراءة DHT22 غير صالحة.");
  }

  uint16_t mq2Raw = analogRead(MQ2_PIN);
  bool mq2Valid = mq2Raw <= 4095;
  float mq2Voltage = (mq2Raw / ADC_MAX_VALUE) * ADC_FULL_SCALE_V;

  bool timeValid;
  String timestamp = timestampNow(timeValid);
  String json = buildJson(temperature, humidity, dhtValid,
                          mq2Raw, mq2Valid, mq2Voltage,
                          timestamp, timeValid);

  Serial.printf("قراءة #%lu | %s | T=%.2f C | H=%.2f %% | MQ2=%u | Wi-Fi=%s\n",
                (unsigned long)sequenceNumber,
                timestamp.c_str(),
                temperature,
                humidity,
                mq2Raw,
                WiFi.status() == WL_CONNECTED ? "متصل" : "منقطع");

  // حتى مع فشل DHT، تُرسل حالة الصلاحية وقراءة MQ-2؛ الخادم يقرر المعالجة.
  if (WiFi.status() == WL_CONNECTED) {
    int httpCode;
    if (postJson(json, httpCode)) {
      Serial.printf("تم إرسال القراءة بنجاح، HTTP=%d\n", httpCode);
    } else {
      Serial.printf("فشل الإرسال، HTTP=%d؛ حفظ مؤقتاً.\n", httpCode);
      if (!appendPending(json)) Serial.println("خطأ: فشل الحفظ المؤقت أيضاً.");
    }
  } else {
    if (appendPending(json)) {
      Serial.printf("الشبكة منقطعة؛ حُفظت القراءة مؤقتاً. المتبقي=%u\n",
                    (unsigned)pendingCount());
    }
  }
}

// =========================== Arduino ===========================
void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("بدء وحدة قراءة ESP32 للإنذار المبكر من الحرائق");

  dht.begin();
  analogReadResolution(12);
  analogSetPinAttenuation(MQ2_PIN, ADC_11db);

  if (!LittleFS.begin(true)) {
    Serial.println("خطأ: تعذر تهيئة LittleFS؛ لن تتوفر قائمة الانتظار المؤقتة.");
  } else {
    Serial.printf("LittleFS جاهز، القراءات المؤجلة=%u\n", (unsigned)pendingCount());
  }

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.persistent(false);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  lastWiFiAttemptAt = millis();

  // القراءة الأولى بعد التهيئة، ثم كل ثانيتين.
  takeReadingAndSend();
  nextReadingAt = millis() + READ_INTERVAL_MS;
}

void loop() {
  maintainConnectivity();

  if (WiFi.status() == WL_CONNECTED) {
    static bool wasConnected = false;
    if (!wasConnected) {
      Serial.print("Wi-Fi متصل، عنوان IP: ");
      Serial.println(WiFi.localIP());
      wasConnected = true;
      clockWasSynchronized = false;
      requestNtpSync();
    }
    flushPending();
  } else {
    static bool wasDisconnected = false;
    if (!wasDisconnected) {
      Serial.println("Wi-Fi غير متصل؛ ستستمر القراءة والحفظ المؤقت.");
      wasDisconnected = true;
    }
  }

  // جدولة مبنية على millis بدلاً من delay طويل.
  if ((long)(millis() - nextReadingAt) >= 0) {
    takeReadingAndSend();
    nextReadingAt += READ_INTERVAL_MS;

    // منع تنفيذ عدة قراءات متتابعة إذا تأخر HTTP أو انقطعت الشبكة.
    if ((long)(millis() - nextReadingAt) >= 0) {
      nextReadingAt = millis() + READ_INTERVAL_MS;
    }
  }

  delay(5);
}
