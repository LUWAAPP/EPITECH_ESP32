#pragma once

#include <ArduinoJson.h>
#include <cmath>
#include <ctime>

namespace campus {

struct Reading {
    const char* variable;
    const char* unit;
    double sum = 0;
    unsigned count = 0;

    Reading(const char* name, const char* units) : variable(name), unit(units) {}

    void add(double value) {
        if (std::isfinite(value)) {
            sum += value;
            ++count;
        }
    }
};

struct Window {
    Reading temperature{"temperature", "degC"};
    Reading humidity{"humidity", "%RH"};
    Reading co2{"co2", "ppm"};
    Reading pm25{"pm25", "ug/m3"};
    Reading sound{"sound_peak_to_peak", "adc_counts"};

    // One message per nonempty series. All means describe the same window end.
    template <typename Send>
    void emit(time_t end, const char* node, const char* boot, uint32_t& seq, Send send) const {
        struct tm utc;
        char stamp[21];
        if (!gmtime_r(&end, &utc) || utc.tm_year < 100 || utc.tm_year > 300 ||
            !strftime(stamp, sizeof(stamp), "%Y-%m-%dT%H:%M:%SZ", &utc)) return;

        JsonDocument doc;
        doc["schema_version"] = 1;
        doc["node_id"] = node;
        doc["boot_id"] = boot;
        doc["measured_at"] = stamp;
        doc["quality"] = "ok";
        doc["source"] = "physical";
        for (const Reading* r : {&temperature, &humidity, &co2, &pm25, &sound}) {
            if (!r->count) continue;
            doc["seq"] = ++seq;
            doc["variable"] = r->variable;
            doc["unit"] = r->unit;
            doc["value"] = r->sum / r->count;
            char payload[384];
            if (doc.overflowed()) return;
            size_t length = serializeJson(doc, payload, sizeof(payload));
            if (length < sizeof(payload)) send(payload, length);
        }
    }
};

}  // namespace campus
