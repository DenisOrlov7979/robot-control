# Robot Control

Android-приложение для управления роботом по Bluetooth.

## Что внутри

- `app` - основное Android-приложение.
- `virtualjoystick` - локальная библиотека виртуального джойстика, которая нужна для сборки проекта.
- `robot_car_controller.ino` - скетч для контроллера робота.

## Как собрать

```powershell
.\gradlew.bat assembleDebug
```

Готовый debug APK появится здесь:

```text
app/build/outputs/apk/debug/app-debug.apk
```

## Важно про virtualjoystick

Проект зависит от локального модуля `virtualjoystick` через `implementation(project(":virtualjoystick"))`.
Если скачать только исходники `app` без папки `virtualjoystick`, проект не соберется.

Если скачать только готовый `.apk`, собирать ничего не нужно: библиотека уже упакована внутрь APK.
