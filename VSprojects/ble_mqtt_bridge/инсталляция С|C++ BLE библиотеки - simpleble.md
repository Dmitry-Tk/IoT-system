Установите SimpleBLE
Начните с локального клонирования репозитория SimpleBLE:

git clone https://github.com/simpleble/simpleble.git
cd simpleble/simpleble

Ошибка возникает из-за отсутствия в системе утилиты `pkg-config`, которую CMake использует для поиска системных зависимостей (в данном случае библиотеки DBus, необходимой для работы Bluetooth в Linux). Кроме того, для сборки SimpleBLE на Linux потребуются заголовочные файлы BlueZ и DBus.

---

### Решение проблемы

1. **Установка pkg-config и зависимостей Bluetooth:**
Выполните команду для установки пакета `pkg-config` и библиотек разработки `libdbus-1-dev` и `libudev-dev`:

`sudo apt update && sudo apt install -y pkg-config libdbus-1-dev libudev-dev`

*Verification:* Утилита должна успешно установиться. Проверить доступность можно командой `pkg-config --version`.


2. **Очистка и повторная конфигурация CMake:**
Удалите созданную директорию сборки, чтобы сбросить кэш ошибок CMake, и запустите конфигурацию заново:

`rm -rf build_simpleble`

`cmake -S . -B build_simpleble`

*Verification:* CMake должен завершить конфигурацию фразой `-- Configuring done` без сообщений об ошибках.


3. **Компиляция библиотеки:**
Запустите сборку проекта:

`cmake --build build_simpleble`

*Verification:* Процесс компиляции завершится до 100% без ошибок линковки.
