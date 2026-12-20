# VoiceLabBot — Telegram TTS бот на ElevenLabs

Бот принимает текст и возвращает голосовое сообщение через [ElevenLabs API](https://elevenlabs.io).

---

## 1. Получить токен бота

1. Открой Telegram → найди **@BotFather**
2. Напиши `/newbot`
3. Введи имя: `VoiceLabBot` (или любое)
4. Введи username: `VoiceLabBot` (должен заканчиваться на `bot`)
5. Скопируй токен вида `7123456789:AAF...`
6. В файле `main.cpp` замени строку:
   ```cpp
   static const std::string BOT_TOKEN = "YOUR_BOT_TOKEN";
   ```
   на:
   ```cpp
   static const std::string BOT_TOKEN = "7123456789:AAF...";  // твой токен
   ```

---

## 2. Зависимости (vcpkg)

```bash
# Установить vcpkg (один раз)
git clone https://github.com/microsoft/vcpkg.git
cd vcpkg
./bootstrap-vcpkg.sh        # Linux/macOS
# или
.\bootstrap-vcpkg.bat       # Windows

# Установить пакеты
./vcpkg install tgbot-cpp curl nlohmann-json openssl
```

---

## 3. Сборка (CMake)

```bash
mkdir build && cd build

cmake .. \
  -DCMAKE_TOOLCHAIN_FILE=/path/to/vcpkg/scripts/buildsystems/vcpkg.cmake \
  -DCMAKE_BUILD_TYPE=Release

cmake --build . --config Release
```

На Windows (Visual Studio):
```powershell
cmake .. `
  -DCMAKE_TOOLCHAIN_FILE="C:\vcpkg\scripts\buildsystems\vcpkg.cmake" `
  -G "Visual Studio 17 2022"
cmake --build . --config Release
```

---

## 4. Запуск

```bash
./tts_bot        # Linux/macOS
tts_bot.exe      # Windows
```

Файл `voices.json` должен лежать рядом с бинарником (CMake копирует его автоматически).

---

## 5. Команды бота

| Команда | Описание |
|---------|----------|
| `/start` | Приветствие |
| `/voice` | Меню выбора голоса |
| `/voices` | Список всех голосов |
| `/addvoice [имя] [voice_id]` | Добавить кастомный голос |
| `/help` | Справка с примерами |
| Любой текст | Озвучить и отправить |

---

## 6. Деплой на сервер (Linux)

```bash
# Скопировать бинарник и voices.json на сервер
scp build/tts_bot voices.json user@server:/opt/voicelabbot/

# Создать systemd-сервис
sudo nano /etc/systemd/system/tts_bot.service
```

```ini
[Unit]
Description=VoiceLabBot
After=network.target

[Service]
WorkingDirectory=/opt/voicelabbot
ExecStart=/opt/voicelabbot/tts_bot
Restart=always
RestartSec=5

[Install]
WantedBy=multi-user.target
```

```bash
sudo systemctl enable --now tts_bot
sudo journalctl -u tts_bot -f   # смотреть логи
```

---

## 7. Переменные окружения (опционально)

Вместо хардкода в код можно читать токен из env:
```cpp
const char* tok = std::getenv("BOT_TOKEN");
static const std::string BOT_TOKEN = tok ? tok : "";
```

Тогда запуск:
```bash
BOT_TOKEN="7123456789:AAF..." ./tts_bot
```

---

## 8. Деплой на Railway (бесплатно)

Railway собирает Docker-образ прямо из репозитория и запускает контейнер.

### Шаги

1. **Зарегистрироваться** на [railway.app](https://railway.app) (GitHub-аккаунт удобнее всего).

2. **Получить токен бота у @BotFather**
   - Открой Telegram → @BotFather → `/newbot`
   - Скопируй токен вида `7123456789:AAF...`

3. **Залить код в GitHub-репозиторий**
   ```bash
   git init
   git add .
   git commit -m "init"
   git remote add origin https://github.com/ВашUsername/voicelabbot.git
   git push -u origin main
   ```

4. **Создать проект в Railway**
   - Dashboard → **New Project** → **Deploy from GitHub**
   - Выбери свой репозиторий
   - Railway найдёт `Dockerfile` и `railway.json` автоматически

5. **Добавить переменные окружения**
   - В Railway: вкладка **Variables** → **New Variable**
   - Добавь два значения:

   | Переменная | Значение |
   |---|---|
   | `BOT_TOKEN` | токен от @BotFather |
   | `ELEVENLABS_API_KEY` | `sk_0ac7...` |

6. **Задеплоить**
   - Нажми **Deploy** (или просто сделай `git push` — Railway деплоит автоматически)
   - Вкладка **Deployments** покажет прогресс сборки

7. **Проверить** — открой бота в Telegram и напиши `/start`

> ⚠️ Бесплатный план Railway: 500 часов в месяц. Одному боту хватает.

---

## Голоса ElevenLabs по умолчанию

| Голос | Пол | voice_id |
|-------|-----|----------|
| Sarah | Женский | `EXAVITQu4vr4xnSDxMaL` |
| Brian | Мужской | `nPczCjzI2devNBz1zQrb` |

Больше голосов: [elevenlabs.io/voice-library](https://elevenlabs.io/voice-library)
