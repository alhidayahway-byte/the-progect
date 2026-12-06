# Fire Guard

تطبيق Android بواجهة عربية RTL لمراقبة ESP32 وDHT22 وMQ-2، وعرض نتيجة نموذج Random Forest من خادم Python.

## الشاشات

- الرئيسية: حالة Fire Guard، الاتصال، مستوى الخطر وآخر تحديث.
- مراقبة المستشعرات: الحرارة والرطوبة وMQ-2 والجهد.
- التنبؤ: آمن، غير آمن بزيادة طفيفة، تحذير، حريق.
- التنبيهات: التنبيهات الواردة وتاريخها.
- سجل القراءات: القراءة والتنبؤ السابق.
- معلومات النظام والإعدادات: عنوان الخادم والوضع التجريبي.

## التشغيل

يتطلب Flutter SDK وAndroid SDK:

```bash
flutter pub get
flutter run
```

تم تفعيل بيانات تجريبية افتراضياً. من الإعدادات أوقف «الوضع التجريبي» واكتب عنوان خادم Python، مثل:

```text
http://192.168.1.100:5000
```

يستقبل التطبيق:

```text
GET /api/latest?limit=50
```

والحقول المتوقعة:

```text
timestamp
temperature_c
humidity_percent
mq2_raw
voltage_v
predicted_label
prediction_probability
risk_score
is_alert
```

يجب أن يكون الهاتف والحاسوب على Wi-Fi نفسها، وأن يسمح جدار الحماية بالمنفذ 5000.

## APK

```bash
flutter clean
flutter pub get
flutter build apk --release
```

الناتج عادةً:

```text
build/app/outputs/flutter-apk/app-release.apk
```

للتثبيت عبر USB:

```bash
flutter install
```

## إشعارات Android

يعتمد المشروع على `flutter_local_notifications`. في Android 13+ سيطلب التطبيق صلاحية الإشعارات. إذا كان مشروع Flutter الذي ستنسخ إليه الملفات لا يملك صلاحية POST_NOTIFICATIONS، أضف داخل `android/app/src/main/AndroidManifest.xml`:

```xml
<uses-permission android:name="android.permission.POST_NOTIFICATIONS" />
```

## بنية الكود

```text
lib/
  main.dart                         # التطبيق والتنقل والشاشات
  app_controller.dart               # الحالة والتحديث والوضع التجريبي
  models/sensor_reading.dart        # نموذج JSON
  services/api_service.dart         # HTTP GET
  services/notification_service.dart# إشعارات Android
```

## ملاحظة

هذه نسخة تطبيقية للتكامل والاختبار. لا تعتبر نتيجة نموذج Random Forest بديلاً عن نظام إنذار حريق معتمد، ولا تعني دقة مضمونة دون بيانات مستقلة ممثلة للظروف الفعلية.
