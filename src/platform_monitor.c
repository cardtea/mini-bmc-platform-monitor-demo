#include "mini_bmc.h"

#include <stdio.h>
#include <string.h>

static void copy_source(char *destination, size_t destination_size,
                        const char *source)
{
    if ((destination == NULL) || (destination_size == 0u))
    {
        return;
    }

    if (source == NULL)
    {
        destination[0] = '\0';
        return;
    }

    (void)strncpy(destination, source, destination_size - 1u);
    destination[destination_size - 1u] = '\0';
}

static EventSeverity severity_for_state(SensorState state)
{
    if ((state == SENSOR_STATE_CRITICAL) ||
        (state == SENSOR_STATE_STALE))
    {
        return EVENT_SEVERITY_CRITICAL;
    }

    if (state == SENSOR_STATE_WARNING)
    {
        return EVENT_SEVERITY_WARNING;
    }

    return EVENT_SEVERITY_INFO;
}

static void append_sensor_event(PlatformMonitor *monitor,
                                const Sensor *sensor,
                                const SensorSample *sample,
                                const SensorUpdateResult *result)
{
    EventEntry entry = {0};

    entry.timestamp_ms = sample->timestamp_ms;
    entry.code = EVENT_SENSOR_STATE_CHANGED;
    entry.severity = severity_for_state(result->current_state);
    copy_source(entry.source, sizeof(entry.source), sensor->config.name);
    entry.previous_state = result->previous_state;
    entry.current_state = result->current_state;
    entry.value = sensor->value;
    entry.health_flags = monitor->health_flags;
    (void)event_log_append(&monitor->event_log, &entry);
}

static void append_power_event(PlatformMonitor *monitor, EventCode code,
                               EventSeverity severity, uint32_t timestamp_ms)
{
    EventEntry entry = {0};

    entry.timestamp_ms = timestamp_ms;
    entry.code = code;
    entry.severity = severity;
    copy_source(entry.source, sizeof(entry.source), "host_power");
    entry.previous_state = SENSOR_STATE_UNKNOWN;
    entry.current_state = SENSOR_STATE_UNKNOWN;
    entry.health_flags = monitor->health_flags;
    (void)event_log_append(&monitor->event_log, &entry);
}

void platform_monitor_init(PlatformMonitor *monitor)
{
    SensorConfig cpu_config = {
        "cpu_temp",
        "C",
        SENSOR_HIGH_IS_BAD,
        85.0f,
        90.0f,
        5.0f,
        2u,
        3000u};
    SensorConfig fan_config = {
        "fan_rpm",
        "RPM",
        SENSOR_LOW_IS_BAD,
        2000.0f,
        1000.0f,
        300.0f,
        2u,
        3000u};

    if (monitor == NULL)
    {
        return;
    }

    (void)memset(monitor, 0, sizeof(*monitor));
    sensor_init(&monitor->sensors[SENSOR_CPU_TEMP], &cpu_config);
    sensor_init(&monitor->sensors[SENSOR_FAN_RPM], &fan_config);
    event_log_init(&monitor->event_log);
    monitor->power_state = HOST_POWER_OFF;
    platform_monitor_refresh_health(monitor);
}

void platform_monitor_refresh_health(PlatformMonitor *monitor)
{
    SensorState cpu_state = SENSOR_STATE_UNKNOWN;
    SensorState fan_state = SENSOR_STATE_UNKNOWN;

    if (monitor == NULL)
    {
        return;
    }

    monitor->health_flags = 0u;
    cpu_state = monitor->sensors[SENSOR_CPU_TEMP].state;
    fan_state = monitor->sensors[SENSOR_FAN_RPM].state;

    if (cpu_state == SENSOR_STATE_WARNING)
    {
        monitor->health_flags |= HEALTH_FLAG_CPU_WARNING;
    }
    else if (cpu_state == SENSOR_STATE_CRITICAL)
    {
        monitor->health_flags |= HEALTH_FLAG_CPU_CRITICAL;
    }
    else if ((cpu_state == SENSOR_STATE_STALE) ||
             (cpu_state == SENSOR_STATE_UNKNOWN))
    {
        monitor->health_flags |= HEALTH_FLAG_SENSOR_UNAVAILABLE;
    }

    if (fan_state == SENSOR_STATE_WARNING)
    {
        monitor->health_flags |= HEALTH_FLAG_FAN_WARNING;
    }
    else if (fan_state == SENSOR_STATE_CRITICAL)
    {
        monitor->health_flags |= HEALTH_FLAG_FAN_CRITICAL;
    }
    else if ((fan_state == SENSOR_STATE_STALE) ||
             (fan_state == SENSOR_STATE_UNKNOWN))
    {
        monitor->health_flags |= HEALTH_FLAG_SENSOR_UNAVAILABLE;
    }

    if ((monitor->health_flags &
         (HEALTH_FLAG_CPU_CRITICAL | HEALTH_FLAG_FAN_CRITICAL |
          HEALTH_FLAG_SENSOR_UNAVAILABLE)) != 0u)
    {
        monitor->overall_health = HEALTH_CRITICAL;
    }
    else if ((monitor->health_flags &
              (HEALTH_FLAG_CPU_WARNING | HEALTH_FLAG_FAN_WARNING)) != 0u)
    {
        monitor->overall_health = HEALTH_WARNING;
    }
    else
    {
        monitor->overall_health = HEALTH_OK;
    }
}

bool platform_monitor_update_sensor(PlatformMonitor *monitor,
                                    SensorId sensor_id,
                                    const SensorSample *sample)
{
    SensorUpdateResult result;
    Sensor *sensor = NULL;

    if ((monitor == NULL) || (sample == NULL) ||
        ((size_t)sensor_id >= MINI_BMC_SENSOR_COUNT))
    {
        return false;
    }

    sensor = &monitor->sensors[sensor_id];
    result = sensor_process_sample(sensor, sample);
    platform_monitor_refresh_health(monitor);

    if (result.state_changed)
    {
        append_sensor_event(monitor, sensor, sample, &result);
    }

    return result.state_changed;
}

bool platform_monitor_request_power_on(PlatformMonitor *monitor,
                                       uint32_t timestamp_ms)
{
    uint32_t blocking_flags =
        HEALTH_FLAG_CPU_CRITICAL | HEALTH_FLAG_FAN_CRITICAL |
        HEALTH_FLAG_SENSOR_UNAVAILABLE;

    if (monitor == NULL)
    {
        return false;
    }

    platform_monitor_refresh_health(monitor);

    if ((monitor->health_flags & blocking_flags) != 0u)
    {
        append_power_event(monitor, EVENT_POWER_ON_BLOCKED,
                           EVENT_SEVERITY_CRITICAL, timestamp_ms);
        return false;
    }

    if (monitor->power_state == HOST_POWER_OFF)
    {
        monitor->power_state = HOST_POWER_ON;
        append_power_event(monitor, EVENT_POWER_ON_ALLOWED,
                           EVENT_SEVERITY_INFO, timestamp_ms);
    }

    return true;
}

void platform_monitor_power_off(PlatformMonitor *monitor,
                                uint32_t timestamp_ms)
{
    if (monitor == NULL)
    {
        return;
    }

    if (monitor->power_state == HOST_POWER_ON)
    {
        monitor->power_state = HOST_POWER_OFF;
        append_power_event(monitor, EVENT_POWERED_OFF,
                           EVENT_SEVERITY_INFO, timestamp_ms);
    }
}

const char *overall_health_string(OverallHealth health)
{
    switch (health)
    {
        case HEALTH_OK:
            return "OK";
        case HEALTH_WARNING:
            return "WARNING";
        case HEALTH_CRITICAL:
            return "CRITICAL";
        default:
            return "INVALID";
    }
}

const char *power_state_string(HostPowerState state)
{
    switch (state)
    {
        case HOST_POWER_OFF:
            return "OFF";
        case HOST_POWER_ON:
            return "ON";
        default:
            return "INVALID";
    }
}
