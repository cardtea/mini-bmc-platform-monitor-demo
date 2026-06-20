#ifndef MINI_BMC_H
#define MINI_BMC_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MINI_BMC_NAME_LEN 24u
#define MINI_BMC_UNIT_LEN 8u
#define MINI_BMC_EVENT_CAPACITY 8u
#define MINI_BMC_SENSOR_COUNT 2u

typedef enum
{
    SENSOR_HIGH_IS_BAD = 0,
    SENSOR_LOW_IS_BAD
} SensorDirection;

typedef enum
{
    SENSOR_STATE_UNKNOWN = 0,
    SENSOR_STATE_NORMAL,
    SENSOR_STATE_WARNING,
    SENSOR_STATE_CRITICAL,
    SENSOR_STATE_STALE
} SensorState;

typedef enum
{
    HEALTH_OK = 0,
    HEALTH_WARNING,
    HEALTH_CRITICAL
} OverallHealth;

typedef enum
{
    EVENT_SEVERITY_INFO = 0,
    EVENT_SEVERITY_WARNING,
    EVENT_SEVERITY_CRITICAL
} EventSeverity;

typedef enum
{
    EVENT_SENSOR_STATE_CHANGED = 0,
    EVENT_POWER_ON_ALLOWED,
    EVENT_POWER_ON_BLOCKED,
    EVENT_POWERED_OFF,
    EVENT_TEST_INJECTED
} EventCode;

typedef enum
{
    HOST_POWER_OFF = 0,
    HOST_POWER_ON
} HostPowerState;

typedef enum
{
    SENSOR_CPU_TEMP = 0,
    SENSOR_FAN_RPM
} SensorId;

enum
{
    HEALTH_FLAG_CPU_WARNING = 1u << 0,
    HEALTH_FLAG_CPU_CRITICAL = 1u << 1,
    HEALTH_FLAG_FAN_WARNING = 1u << 2,
    HEALTH_FLAG_FAN_CRITICAL = 1u << 3,
    HEALTH_FLAG_SENSOR_UNAVAILABLE = 1u << 4
};

typedef struct
{
    char name[MINI_BMC_NAME_LEN];
    char unit[MINI_BMC_UNIT_LEN];
    SensorDirection direction;
    float warning_threshold;
    float critical_threshold;
    float hysteresis;
    uint8_t failures_before_stale;
    uint32_t stale_timeout_ms;
} SensorConfig;

typedef struct
{
    bool read_ok;
    float value;
    uint32_t timestamp_ms;
} SensorSample;

typedef struct
{
    SensorConfig config;
    float value;
    uint32_t last_good_timestamp_ms;
    uint8_t consecutive_failures;
    bool has_good_sample;
    SensorState state;
} Sensor;

typedef struct
{
    bool state_changed;
    SensorState previous_state;
    SensorState current_state;
} SensorUpdateResult;

typedef struct
{
    uint32_t id;
    uint32_t timestamp_ms;
    EventCode code;
    EventSeverity severity;
    char source[MINI_BMC_NAME_LEN];
    SensorState previous_state;
    SensorState current_state;
    float value;
    uint32_t health_flags;
} EventEntry;

typedef struct
{
    EventEntry entries[MINI_BMC_EVENT_CAPACITY];
    size_t head;
    size_t count;
    uint32_t next_id;
    uint32_t overwritten_count;
} EventLog;

typedef struct
{
    Sensor sensors[MINI_BMC_SENSOR_COUNT];
    EventLog event_log;
    uint32_t health_flags;
    OverallHealth overall_health;
    HostPowerState power_state;
} PlatformMonitor;

void sensor_init(Sensor *sensor, const SensorConfig *config);
SensorUpdateResult sensor_process_sample(Sensor *sensor,
                                         const SensorSample *sample);
const char *sensor_state_string(SensorState state);

void event_log_init(EventLog *log);
uint32_t event_log_append(EventLog *log, const EventEntry *entry);
const EventEntry *event_log_get(const EventLog *log, size_t oldest_index);
const char *event_code_string(EventCode code);
const char *event_severity_string(EventSeverity severity);

void platform_monitor_init(PlatformMonitor *monitor);
bool platform_monitor_update_sensor(PlatformMonitor *monitor,
                                    SensorId sensor_id,
                                    const SensorSample *sample);
bool platform_monitor_request_power_on(PlatformMonitor *monitor,
                                       uint32_t timestamp_ms);
void platform_monitor_power_off(PlatformMonitor *monitor,
                                uint32_t timestamp_ms);
void platform_monitor_refresh_health(PlatformMonitor *monitor);
const char *overall_health_string(OverallHealth health);
const char *power_state_string(HostPowerState state);

#endif
