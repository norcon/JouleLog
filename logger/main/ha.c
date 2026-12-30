#include <stdio.h>

#include "ha.h"

static const struct {
    const char *key, *name, *unit, *device_class;
    int digits;
} sensors[HA_SENSORS] = {
    [T_SOC] = { "soc", "State of charge", "%", "battery", 1 },
    [T_PACK_V] = { "pack_v", "Battery voltage", "V", "voltage", 1 },
    [T_PACK_A] = { "pack_a", "Battery current", "A", "current", 1 },
    [T_PACK_KW] = { "pack_kw", "Battery power", "kW", "power", 1 },
    [T_SPEED] = { "speed", "Speed", "km/h", "speed", 0 },
    [T_GEAR] = { "gear", "Gear", NULL, NULL, 0 },
    [T_PEDAL] = { "pedal", "Accelerator", "%", NULL, 0 },
    [T_REAR_KW] = { "rear_kw", "Rear motor", "kW", "power", 1 },
    [T_FRONT_KW] = { "front_kw", "Front motor", "kW", "power", 1 },
    [T_TEMP_MAX] = { "temp_max", "Cell temperature max", "°C", "temperature", 1 },
    [T_TEMP_MIN] = { "temp_min", "Cell temperature min", "°C", "temperature", 1 },
    [T_CELL_MAX] = { "cell_max", "Cell voltage max", "V", "voltage", 3 },
    [T_CELL_MIN] = { "cell_min", "Cell voltage min", "V", "voltage", 3 },
    [T_FULL_KWH] = { "full_kwh", "Full capacity", "kWh", "energy_storage", 1 },
    [T_REMAIN_KWH] = { "remain_kwh", "Energy remaining", "kWh", "energy_storage", 1 },
    [T_LV_VOLT] = { "lv_volt", "12 V battery", "V", "voltage", 2 },
    [T_ODO_KM] = { "odometer", "Odometer", "km", "distance", 0 },
    [T_AMBIENT] = { "ambient", "Outside temperature", "°C", "temperature", 1 },
    [T_COOLANT] = { "coolant", "Battery coolant", "°C", "temperature", 1 },
    [T_PACK_TEMP_MIN] = { "pack_temp_min", "Battery temperature min", "°C", "temperature", 1 },
    [T_PACK_TEMP_MAX] = { "pack_temp_max", "Battery temperature max", "°C", "temperature", 1 },
    [T_DCDC_V] = { "dcdc_v", "12 V supply", "V", "voltage", 2 },
    [T_DCDC_A] = { "dcdc_a", "DC/DC current", "A", "current", 1 },
    [T_LV_AMP] = { "lv_amp", "12 V battery current", "A", "current", 2 },
    [T_KWH_OUT] = { "kwh_out", "Energy discharged", "kWh", "energy", 1 },
    [T_KWH_IN] = { "kwh_in", "Energy charged", "kWh", "energy", 1 },
    [T_MAX_REGEN] = { "max_regen", "Regen max", "kW", "power", 0 },
    [T_MAX_DISCHARGE] = { "max_discharge", "Discharge power max", "kW", "power", 0 },
    [T_RANGE_KM] = { "range_km", "Rated range", "km", "distance", 0 },
    [T_WH_KM] = { "wh_km", "Consumption", "Wh/km", NULL, 0 },
};

void ha_config(char *topic, size_t topic_size, char *json, size_t size, int i, const char *id)
{
    snprintf(topic, topic_size, "homeassistant/sensor/%s/%s/config", id, sensors[i].key);
    int n = snprintf(json, size,
        "{\"name\":\"%s\",\"unique_id\":\"%s_%s\",\"state_topic\":\"joulelog/%s/state\","
        // a missing value keeps the previous one in Home Assistant
        "\"value_template\":\"{%% if value_json.%s is defined %%}{{ value_json.%s }}"
        "{%% elif this.state not in ['unknown','unavailable'] %%}{{ this.state }}{%% else %%}{{ None }}{%% endif %%}\","
        "\"device\":{\"identifiers\":[\"%s\"],\"name\":\"JouleLog\",\"model\":\"Teaky V5\"}",
        sensors[i].name, id, sensors[i].key, id, sensors[i].key, sensors[i].key, id);
    if (sensors[i].unit && n < (int)size)
        n += snprintf(json + n, size - n, ",\"unit_of_measurement\":\"%s\"", sensors[i].unit);
    if (sensors[i].device_class && n < (int)size)
        n += snprintf(json + n, size - n, ",\"device_class\":\"%s\"", sensors[i].device_class);
    // running totals, so the Home Assistant energy dashboard can use them
    if ((i == T_KWH_OUT || i == T_KWH_IN) && n < (int)size)
        n += snprintf(json + n, size - n, ",\"state_class\":\"total_increasing\"");
    if (n < (int)size) snprintf(json + n, size - n, "}");
}

void ha_state(char *json, size_t size, const bool *known, const float *values)
{
    static const char *gears[] = { "?", "P", "R", "N", "D" };
    int n = snprintf(json, size, "{");
    const char *sep = "";
    for (int i = 0; i < HA_SENSORS && n < (int)size - 48; i++) {
        if (!known[i]) continue;
        if (i == T_GEAR) {
            int g = (int)values[i];
            n += snprintf(json + n, size - n, "%s\"%s\":\"%s\"", sep, sensors[i].key,
                          gears[g >= 1 && g <= 4 ? g : 0]);
        } else {
            n += snprintf(json + n, size - n, "%s\"%s\":%.*f", sep, sensors[i].key,
                          sensors[i].digits, values[i]);
        }
        sep = ",";
    }
    snprintf(json + n, size - n, "}");
}
