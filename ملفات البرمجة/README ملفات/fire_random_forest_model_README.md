# Random Forest لبيانات DHT22 وMQ-2

الملف `fire_random_forest_model.py` لا ينشئ بيانات أو labels. يجب توفير CSV حقيقي وموسوم بعد مراجعة القراءات.

## تنسيق CSV

الحد الأدنى:

```csv
temperature_c,humidity_percent,mq2_raw,voltage_v,label
24.5,48.0,420,0.34,normal
43.0,68.0,1800,1.45,dangerous
```

يمكن استخدام `safe` و`warning` و`fire` بدلاً من `normal` و`dangerous`.

لمنع تسرب القياسات المتتابعة، أضف عموداً واحداً على الأقل مثل:

```csv
device_id,session_id,timestamp,temperature_c,humidity_percent,mq2_raw,voltage_v,label
esp32-01,session-001,2026-12-03T18:00:00,24.5,48,420,0.34,normal
```

إذا وجد `session_id` أو `group_id` أو `device_id`، يستخدم الكود GroupShuffleSplit لفصل المجموعات. إن لم يوجد، يستخدم stratified split ويطبع تحذيراً لأن العينات المتتابعة قد تكون مترابطة.

## التدريب

```bash
pip install -r requirements_fire_ai.txt
python fire_random_forest_model.py train \
  --csv fire_sensor_readings_labeled.csv \
  --model fire_rf_model.joblib
```

المخرجات تتضمن فقط نتائج محسوبة فعلياً من CSV: Accuracy وPrecision وRecall وF1 وConfusion Matrix وRecall للفئات الخطرة إن وجدت. لا يطبع البرنامج نتيجة قبل نجاح التدريب.

يفشل التدريب إذا كانت البيانات غير موجودة، أو لا تحتوي الأعمدة المطلوبة، أو بعد التنظيف بقيت فئة واحدة، أو لم توجد عينات كافية لكل فئة.

## التنبؤ بقياس جديد

```bash
python fire_random_forest_model.py predict \
  --model fire_rf_model.joblib \
  --temperature 43 \
  --humidity 68 \
  --mq2-raw 1800 \
  --voltage 1.45
```

تتضمن النتيجة:

- `predicted_label`
- `predicted_probability`: احتمال الفئة التي اختارها النموذج.
- `risk_score`: مجموع احتمالات الفئات المعرفة كخطرة.

كلا الرقمين مخرجات احتمالية للنموذج وغير معايرين تلقائياً كاحتمال وقوع حريق.

## دمج الدالة مع Flask

بعد تدريب النموذج:

```python
from fire_random_forest_model import predict_sensor

result = predict_sensor(
    "fire_rf_model.joblib",
    temperature_c=payload.get("temperature_c"),
    humidity_percent=payload.get("humidity_percent"),
    mq2_raw=payload.get("mq2_raw"),
    voltage_v=payload.get("voltage_v"),
)
return jsonify({"ok": True, "prediction": result})
```

إذا لم يوجد النموذج أو كانت القياسات غير صالحة، يجب أن يعيد مسار Flask خطأ واضحاً أو حالة `model_unavailable`، لا تصنيفاً افتراضياً.

## ملاحظات منهجية

- القيم المفقودة لا تُملأ بقيم مخترعة؛ `SimpleImputer` داخل Pipeline يتعلم median من بيانات التدريب فقط.
- يجب أن تكون التسميات من مراجعة فعلية للظروف، لا من عتبات MQ-2 اعتباطية.
- `mq2_raw` قراءة ADC خام وليست ppm.
- ركّز على Recall للفئات الخطرة/حريق، وراجع حالات false negative يدوياً.
- نتائج الاختبار لا تعمم على ظروف لم تظهر في البيانات.
- لا يستخدم النموذج بديلاً عن أنظمة إنذار الحريق المعتمدة.
