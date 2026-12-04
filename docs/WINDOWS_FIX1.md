# Windows fix 1 — EV3 Studio 0.1.0

Исправлена неоднозначность сравнения QJsonValueRef с QJsonArray в tests/test_canvas.cpp, проявившаяся с MSVC19.44 и Qt6.12. Для сравнения JSON-массивов и строк явно вызываются toArray() и toString().

Распакуйте содержимое архива обновления непосредственно в E:\EV3Studio с заменой файлов. В корне обновления находятся tests, docs и SOURCE_MANIFEST.json.

Повторите команду:

```powershell
cd E:\EV3Studio
powershell -NoProfile -ExecutionPolicy Bypass -File .\scripts\build.ps1 -QtRoot "C:\Qt\6.12.0\msvc2022_64" -Test -Run
```

Повторная сборка использует уже скомпилированные файлы. Все тесты остаются включены. После исправления полный набор из пяти CTest-групп прошёл на Qt5.15 и Qt6.8.
