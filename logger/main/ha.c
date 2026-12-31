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
    [T_WH_KM] = { "wh_km", "Rated consumption", "Wh/km", NULL, 0 },
    [T_NEW_KWH] = { "new_kwh", "Capacity when new", "kWh", "energy_storage", 1 },
    [T_SOH] = { "soh", "SOH", "%", NULL, 1 },
    [T_SOH_CALC] = { "soh_calc", "SOH (calculated)", "%", NULL, 1 },
    [T_CELL_DIFF] = { "cell_diff", "Cell voltage difference", "mV", "voltage", 0 },
    [T_AC_KWH] = { "ac_kwh", "Charged on AC", "kWh", "energy", 1 },
    [T_DC_KWH] = { "dc_kwh", "Charged on DC", "kWh", "energy", 1 },
    [T_REGEN_KWH] = { "regen_kwh", "Recuperated", "kWh", "energy", 1 },
    [T_DRIVE_KWH] = { "drive_kwh", "Used for driving", "kWh", "energy", 1 },
    [T_CHG_MIN] = { "charge_left", "Time to full charge", "min", "duration", 0 },
    [T_ISO_KOHM] = { "isolation", "Isolation resistance", "kΩ", NULL, 0 },
    [T_CHG_TYPE] = { "charger", "Charger", NULL, NULL, 0 },
    [T_AC_STATE] = { "ac_state", "AC charging state", NULL, NULL, 0 },
    [T_AC_KW] = { "ac_kw", "AC charging power", "kW", "power", 1 },
    [T_CHG_CAP_KW] = { "charge_cap_kw", "Charging power possible", "kW", "power", 0 },
    [T_STATOR_1] = { "stator_1", "Rear motor temperature 1", "°C", "temperature", 0 },
    [T_STATOR_2] = { "stator_2", "Rear motor temperature 2", "°C", "temperature", 0 },
    [T_BRAKE] = { "brake", "Brake pedal", NULL, NULL, 0 },
    [T_HV_STATE] = { "hv_state", "High voltage system", NULL, NULL, 0 },
    [T_TRIP_KM] = { "trip_km", "Last trip distance", "km", "distance", 1 },
    [T_TRIP_KWH] = { "trip_kwh", "Last trip energy", "kWh", NULL, 2 },
    [T_TRIP_PER100] = { "trip_per100", "Last trip consumption", "kWh/100 km", NULL, 1 },
    [T_LASTCHG_KWH] = { "last_charge_kwh", "Last charge", "kWh", NULL, 2 },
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
    if ((i == T_KWH_OUT || i == T_KWH_IN || (i >= T_AC_KWH && i <= T_DRIVE_KWH)) && n < (int)size)
        n += snprintf(json + n, size - n, ",\"state_class\":\"total_increasing\"");
    if (n < (int)size) snprintf(json + n, size - n, "}");
}

// states that are sent as text
static const char *text_of(int i, int v)
{
    static const char *const gears[] = { "?", "P", "R", "N", "D" };
    static const char *const chargers[] = { "none", "DC", "AC" };
    static const char *const ac[] = { "inactive", "blocked", "standby", "charging", "charger shut down",
                                      "vehicle shut down", "fault" };
    static const char *const hv[] = { "off", "coming up", "going down", "driving", "charging",
                                      "DC charging", "on" };
    static const char *const brake[] = { "released", "pressed" };
#define PICK(list) (v >= 0 && v < (int)(sizeof list / sizeof *list) ? list[v] : "?")
    switch (i) {
    case T_GEAR: return PICK(gears);
    case T_CHG_TYPE: return PICK(chargers);
    case T_AC_STATE: return PICK(ac);
    case T_HV_STATE: return PICK(hv);
    case T_BRAKE: return PICK(brake);
    default: return NULL;
    }
#undef PICK
}

void ha_state(char *json, size_t size, const bool *known, const float *values)
{
    int n = snprintf(json, size, "{");
    const char *sep = "";
    for (int i = 0; i < HA_SENSORS && n < (int)size - 48; i++) {
        if (!known[i]) continue;
        const char *text = text_of(i, (int)values[i]);
        if (text) {
            n += snprintf(json + n, size - n, "%s\"%s\":\"%s\"", sep, sensors[i].key, text);
        } else {
            n += snprintf(json + n, size - n, "%s\"%s\":%.*f", sep, sensors[i].key,
                          sensors[i].digits, values[i]);
        }
        sep = ",";
    }
    snprintf(json + n, size - n, "}");
}
