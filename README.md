# 👶 Smart Infant Incubator 🏆

IoT incubator prototype built with ESP32, MQTT, Node-RED and a Telegram bot. **Awarded Best Project.**

## Features
- Live monitoring: temperature, humidity, pressure, gas, water level, light, door and IR
- SpO2 and heart rate (**simulated with potentiometers**)
- Control of fan, heater indicator, humidifier, alarm LED and buzzer
- Node-RED dashboard with history charts
- Telegram bot [@smart_iot_incubator_bot](https://t.me/smart_iot_incubator_bot): send `/status` for current readings (power/energy values are estimates)
## 🎥 Video Demo

[▶️ Watch the demo here](https://drive.google.com/file/d/1mGtuMqmcf1aXfeQxY7GtIVINOW00xp0h/view?usp=sharing)
## Architecture
`ESP32 → MQTT (broker.hivemq.com, topic incubator/data) → Node-RED → Dashboard / Telegram`

![Dashboard](images/dashboard.png)
![Node-RED flow](images/node-red.png)

## Setup
1. In Node-RED, install `node-red-dashboard` and `node-red-contrib-telegrambot`.
2. Import `node-red/flows.json`.
3. Create a bot with @BotFather, paste its token into the Telegram config node, then Deploy.
4. Open `http://localhost:1880/ui`.

## Note
Educational prototype, **not a medical device**. The public MQTT broker is unencrypted and open, so do not send real patient data.

Presentation (includes the earlier Wokwi simulation design): [docs/presentation.pdf](docs/presentation.pdf)
https://wokwi.com/projects/483234249443174401
