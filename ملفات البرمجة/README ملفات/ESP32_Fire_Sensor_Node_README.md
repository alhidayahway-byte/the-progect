# وحدة قراءة ESP32 لنظام الإنذار المبكر من الحرائق

## التوصيل

### DHT22

| DHT22 | ESP32 DevKitC |
|---|---|
| VCC | 3.3V |
| GND | GND |
| DATA | GPIO4 |

إذا كان DHT22 خاماً وليس وحدة جاهزة، استخدم مقاومة سحب 4.7kΩ إلى 10kΩ بين DATA و3.3V.

### MQ-2

| MQ-2 | ESP32 |
|---|---|
| GND | GND مشترك |
| AO | GPIO34 عبر مقسم جهد |
| VCC | حسب مواصفات الوحدة، غالباً 5V |
| DO | غير مستخدم |

GPIO34 مدخل تناظري فقط. لا توصل AO مباشرة إذا كان يمكن أن يتجاوز 3.3V.
استخدم مقسم جهد، مثلاً:

```text
AO في MQ-2 --- 10kΩ --- GPIO34
                         |
                        20kΩ
                         |
                        GND
```

يجب أن تكون الأرضي مشتركة بين MQ-2 وESP32. يحتاج MQ-2 إلى وقت تسخين واستقرار، وقراءته الخام ليست ppm.

## إعداد الكود

افتح `ESP32_Fire_Sensor_Node.ino` وعدّل:

```cpp
const char* WIFI_SSID = "اسم الشبكة";
const char* WIFI_PASSWORD = "كلمة المرور";
const char* SERVER_URL = "http://192.168.1.100:5000/api/sensors";
```

الإعداد الافتراضي:

```cpp
const unsigned long READ_INTERVAL_MS = 2000UL;
```

يقرأ DHT22 وMQ-2 كل ثانيتين ويرسل القراءة مباشرة إلى الخادم. عند فشل الإرسال تُحفظ القراءة في LittleFS وترسل لاحقاً عند عودة Wi-Fi.

## المكتبات في Arduino IDE

من Library Manager ثبّت:

- DHT sensor library by Adafruit
- Adafruit Unified Sensor

أما `WiFi.h` و`HTTPClient.h` و`LittleFS.h` و`time.h` فتأتي مع حزمة ESP32 Arduino Core.

اختر اللوحة المناسبة مثل:

```text
ESP32 Dev Module
```

ثم افتح Serial Monitor على:

```text
115200 baud
```

## خادم Python

شغّل الخادم السابق:

```bash
python fire_ai_server.py
```

يجب أن يكون الهاتف/الحاسوب وESP32 على الشبكة نفسها، وأن يسمح جدار الحماية بالمنفذ 5000.

نقطة الاستقبال:

```text
POST /api/sensors
Content-Type: application/json
```

مثال البيانات:

```json
{
  "device_id": "esp32-fire-node-01",
  "sequence": 1,
  "timestamp": "2026-12-03 18:40:00",
  "time_valid": true,
  "temperature_c": 27.40,
  "humidity_percent": 45.20,
  "mq2_raw": 520,
  "voltage_v": 0.419,
  "dht_valid": true,
  "mq2_valid": true
}
```

الخادم هو المسؤول عن تنظيف البيانات وتشغيل Random Forest وإرسال نتيجة التنبؤ إلى تطبيق Flutter.

## ملاحظات السلامة والدقة

- `mq2_raw` قيمة ADC خام من 0 إلى 4095، وليست تركيزاً معايراً.
- لا تعتبر القراءة وحدها إثباتاً لوجود حريق.
- يجب معايرة MQ-2 وتجميع بيانات حقيقية واختبار النظام في ظروف مختلفة.
- لا يستبدل النظام أجهزة إنذار الحريق المعتمدة.
