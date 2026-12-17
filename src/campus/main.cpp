#include <Arduino.h>
#include <WiFi.h>
#include <atomic>
#include <esp_crt_bundle.h>
#include <esp_sntp.h>
#include <mqtt_client.h>

#include "hal/hal.h"
#include "telemetry.h"

#if __has_include("secrets.local.h")
#include "secrets.local.h"
#else
// A clean checkout builds and exercises the HAL without trying a shared login.
static constexpr char WIFI_SSID[] = "";
static constexpr char WIFI_PASSWORD[] = "";
static constexpr char NODE_ID[] = "";
static constexpr char DEVICE_USER[] = "";
static constexpr char DEVICE_PASSWORD[] = "";
static constexpr char TELEMETRY_TOPIC[] = "";
#endif

namespace {
constexpr char BROKER[] = "learn-iot.unloquer.org";
constexpr unsigned long WINDOW_MS = 15000;
constexpr unsigned long SAMPLE_MS = 2500;
HAL& hal = HAL::getInstance();
campus::Window window;
unsigned long windowStart, lastSample;
uint32_t seq = 0;
char bootId[17];
esp_mqtt_client_handle_t client = nullptr;
std::atomic<bool> synced{false}, connected{false};

void onMqtt(void*, esp_event_base_t, int32_t id, void* data) {
    auto event = static_cast<esp_mqtt_event_handle_t>(data);
    switch (id) {
        case MQTT_EVENT_CONNECTED:
            connected = true;
            LOG_I("MQTT/TLS connected: %s", TELEMETRY_TOPIC);
            break;
        case MQTT_EVENT_DISCONNECTED:
            connected = false;
            LOG_W("MQTT offline; automatic reconnect enabled");
            break;
        case MQTT_EVENT_ERROR:
            LOG_E("MQTT connection error; check WiFi, clock, TLS and device credentials");
            break;
        case MQTT_EVENT_PUBLISHED:
            LOG_I("PUBACK id=%d", event->msg_id);
            break;
    }
}

void startMqtt() {
    esp_mqtt_client_config_t config = {};
    config.host = BROKER;
    config.port = 8883;
    config.transport = MQTT_TRANSPORT_OVER_SSL;
    config.crt_bundle_attach = esp_crt_bundle_attach;
    config.username = DEVICE_USER;
    config.password = DEVICE_PASSWORD;
    config.client_id = bootId;
    client = esp_mqtt_client_init(&config);
    if (!client || esp_mqtt_client_register_event(client, MQTT_EVENT_ANY, onMqtt, nullptr) != ESP_OK ||
        esp_mqtt_client_start(client) != ESP_OK) {
        if (client) esp_mqtt_client_destroy(client);
        client = nullptr;
        LOG_E("Could not start ESP-MQTT");
    }
}

void network(unsigned long now) {
    static unsigned long lastAttempt = 0;
    static bool wasOnline = false;
    if (!WIFI_SSID[0]) return;
    if (WiFi.status() != WL_CONNECTED) {
        wasOnline = false;
        if (now - lastAttempt >= 15000) {
            lastAttempt = now;
            LOG_W("WiFi offline; retrying");
            WiFi.reconnect();
        }
        return;
    }
    if (!wasOnline) {
        wasOnline = true;
        LOG_I("WiFi connected; requesting UTC");
        configTime(0, 0, "pool.ntp.org", "time.google.com");
    }
    if (!client && synced && now - lastAttempt >= 10000) {
        lastAttempt = now;
        startMqtt();
    }
}

void sample() {
    float temp, humidity;
    if (hal.isSensorInitialized(SENSOR_TEMPERATURE) &&
        hal.getTemperatureSensor().read(temp, humidity)) {
        window.temperature.add(temp);
        window.humidity.add(humidity);
    }
    int ppm;
    int8_t internalTemp;
    if (hal.isSensorInitialized(SENSOR_CO2) && hal.getCO2Sensor().read(ppm, internalTemp))
        window.co2.add(ppm);
    uint16_t pm;
    if (hal.isSensorInitialized(SENSOR_PM) && hal.getPMSensor().read(pm)) window.pm25.add(pm);
    unsigned int amplitude;
    if (hal.isSensorInitialized(SENSOR_SOUND) && hal.getSoundSensor().read(amplitude))
        window.sound.add(amplitude);
}

void publish(const char* payload, size_t length) {
    // The MQTT task owns retransmission. Never grow its outbox through an outage.
    if (!connected || esp_mqtt_client_get_outbox_size(client) >= 8192) {
        LOG_W("Dropped (offline or backlog): %s", payload);
        return;
    }
    int id = esp_mqtt_client_enqueue(client, TELEMETRY_TOPIC, payload, length, 1, 0, false);
    if (id < 0) LOG_E("MQTT enqueue failed");
    else LOG_I("queued id=%d %s", id, payload);
}
}  // namespace

void setup() {
    Logger::getInstance().begin(115200, LOG_INFO);
    LOG_I("v1.1-campus on %s", ARDUINO_BOARD);
    if (!hal.init()) LOG_W("Continuing with the available sensors");
    if (WIFI_SSID[0]) {
        WiFi.persistent(false);
        WiFi.mode(WIFI_STA);
        snprintf(bootId, sizeof(bootId), "%08lx%08lx", (unsigned long)esp_random(), (unsigned long)esp_random());
        sntp_set_time_sync_notification_cb([](struct timeval*) { synced = true; });
        WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    } else {
        LOG_W("No campus settings. Run tools/configure_campus.py and reflash.");
    }
    windowStart = millis();
    lastSample = windowStart - SAMPLE_MS;
}

void loop() {
    hal.update();
    unsigned long now = millis();
    network(now);
    if (now - lastSample >= SAMPLE_MS) {
        lastSample = now;
        sample();
    }
    now = millis();
    if (now - windowStart >= WINDOW_MS) {
        windowStart = now;
        if (synced) window.emit(time(nullptr), NODE_ID, bootId, seq, publish);
        else LOG_W("No UTC sync; discarding window without a timestamp");
        window = campus::Window{};
    }
    delay(5);
}
