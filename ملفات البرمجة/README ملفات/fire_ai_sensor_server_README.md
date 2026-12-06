# خادم تجهيز وتدريب نموذج إنذار الحرائق

هذا البرنامج يستقبل قراءات ESP32، ينظفها، يحفظها في SQLite وCSV، ويطبق Random Forest بعد وجود بيانات موسومة فعلياً.

## تثبيت المكتبات

```bash
python -m venv .venv
source .venv/bin/activate       # Linux/macOS
# .venv\\Scripts\\activate      # Windows
pip install -r requirements_fire_ai.txt
```

## تشغيل الخادم

```bash
python fire_ai_sensor_server.py
```

يستمع افتراضياً على:

```text
http://0.0.0.0:5000
```

اضبط ESP32 على عنوان الحاسوب داخل الشبكة، مثلاً:

```cpp
const char* SERVER_URL = "http://192.168.1.100:5000/api/sensors";
```

يجب أن يكون ESP32 والحاسوب على شبكة Wi-Fi نفسها، وأن يسمح جدار الحماية بالمنفذ 5000.

## JSON من ESP32

```json
{
  "device_id": "esp32-fire-node-01",
  "sequence": 15,
  "timestamp": "2026-12-03 18:50:00",
  "temperature_c": 31.5,
  "humidity_percent": 46.8,
  "mq2_raw": 1240,
  "voltage_v": 0.998,
  "dht_valid": true,
  "mq2_valid": true
}
```

حقل `label` اختياري عند الاستقبال. إذا غاب، تُحفظ القراءة دون أن تدخل التدريب.

## الوسم الموثوق

لا يخلق البرنامج تسميات من حدود الحرارة أو MQ-2. بعد مراجعة القراءة من فني/مسؤول التجربة، يمكن وسمها يدوياً:

```bash
curl -X POST http://127.0.0.1:5000/api/label \
  -H "Content-Type: application/json" \
  -d '{"reading_id": 15, "label": "normal"}'
```

أو:

```bash
curl -X POST http://127.0.0.1:5000/api/label \
  -H "Content-Type: application/json" \
  -d '{"reading_id": 16, "label": "fire"}'
```

التسميات المقبولة:

```text
normal, dangerous, safe, safe_increase, warning, fire
```

يمكن أيضاً إرسال `label` مع JSON الأصلي إذا كان الوسم موثقاً فعلياً.

## التدريب

بعد جمع بيانات موسومة كافية:

```bash
curl -X POST http://127.0.0.1:5000/train
```

البرنامج يرفض التدريب إذا لم تتوفر 30 قراءة موسومة افتراضياً، أو فئة واحدة فقط، أو أقل من قراءتين لإحدى الفئات. غيّر الحد عبر:

```bash
FIRE_AI_MIN_ROWS=50 python fire_ai_sensor_server.py
```

يتم تقسيم البيانات إلى تدريب واختبار بطريقة stratified، وتوجد المعالجة الوسيطة `SimpleImputer` داخل Pipeline حتى لا تتسرب إحصاءات القيم المفقودة من الاختبار إلى التدريب.

يحفظ النموذج في:

```text
fire_random_forest_supervised.joblib
```

ولا يعاد التدريب عند كل قراءة؛ يعاد تحميل النموذج الموجود للتنبؤ فقط.

## واجهات المتابعة

```text
GET  /health
GET  /api/latest?limit=50
GET  /api/metrics
POST /api/sensors
POST /api/label
POST /train
```

إذا لم يوجد نموذج مدرب، يعيد `/api/sensors` القراءة محفوظة مع ملاحظة أن التنبؤ غير متاح، ولا يختلق نتيجة.

## الملفات الناتجة

- `fire_sensor_readings.sqlite3`: سجل القراءات والتنبؤات.
- `fire_sensor_readings.csv`: سجل قابل للتحليل في Excel/Pandas.
- `fire_random_forest_supervised.joblib`: النموذج بعد تدريب موثق.

## حدود مهمة

- `mq2_raw` قراءة ADC خام وليست ppm معايرة.
- الدقة والاستدعاء وF1 تقيس مجموعة الاختبار المتاحة فقط.
- يجب الاهتمام خصوصاً بـ `fire_recall`، لأن فقدان حالة حريق أخطر من إنذار كاذب.
- لا يُستخدم النموذج بديلاً عن أجهزة إنذار الحريق المعتمدة.
