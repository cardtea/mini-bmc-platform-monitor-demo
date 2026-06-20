#include "mini_bmc.h"

#include <limits.h>
#include <math.h>
#include <string.h>

static void copy_text(char *destination, size_t destination_size,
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

static SensorState evaluate_high_is_bad(const Sensor *sensor, float value)
{
    const SensorConfig *config = &sensor->config;

    if (value >= config->critical_threshold)
    {
        return SENSOR_STATE_CRITICAL;
    }

    if ((sensor->state == SENSOR_STATE_CRITICAL) &&
        (value > (config->critical_threshold - config->hysteresis)))
    {
        return SENSOR_STATE_CRITICAL;
    }

    if (value >= config->warning_threshold)
    {
        return SENSOR_STATE_WARNING;
    }

    if (((sensor->state == SENSOR_STATE_WARNING) ||
         (sensor->state == SENSOR_STATE_CRITICAL)) &&
        (value > (config->warning_threshold - config->hysteresis)))
    {
        return SENSOR_STATE_WARNING;
    }

    return SENSOR_STATE_NORMAL;
}

static SensorState evaluate_low_is_bad(const Sensor *sensor, float value)
{
    const SensorConfig *config = &sensor->config;

    if (value <= config->critical_threshold)
    {
        return SENSOR_STATE_CRITICAL;
    }

    if ((sensor->state == SENSOR_STATE_CRITICAL) &&
        (value < (config->critical_threshold + config->hysteresis)))
    {
        return SENSOR_STATE_CRITICAL;
    }

    if (value <= config->warning_threshold)
    {
        return SENSOR_STATE_WARNING;
    }

    if (((sensor->state == SENSOR_STATE_WARNING) ||
         (sensor->state == SENSOR_STATE_CRITICAL)) &&
        (value < (config->warning_threshold + config->hysteresis)))
    {
        return SENSOR_STATE_WARNING;
    }

    return SENSOR_STATE_NORMAL;
}

static SensorState evaluate_value(const Sensor *sensor, float value)
{
    if (sensor->config.direction == SENSOR_LOW_IS_BAD)
    {
        return evaluate_low_is_bad(sensor, value);
    }

    return evaluate_high_is_bad(sensor, value);
}

void sensor_init(Sensor *sensor, const SensorConfig *config)
{
    if ((sensor == NULL) || (config == NULL))
    {
        return;
    }

    (void)memset(sensor, 0, sizeof(*sensor));
    copy_text(sensor->config.name, sizeof(sensor->config.name), config->name);
    copy_text(sensor->config.unit, sizeof(sensor->config.unit), config->unit);
    sensor->config.direction = config->direction;
    sensor->config.warning_threshold = config->warning_threshold;
    sensor->config.critical_threshold = config->critical_threshold;
    sensor->config.hysteresis = config->hysteresis;
    sensor->config.failures_before_stale = config->failures_before_stale;
    sensor->config.stale_timeout_ms = config->stale_timeout_ms;
    sensor->state = SENSOR_STATE_UNKNOWN;
}

SensorUpdateResult sensor_process_sample(Sensor *sensor,
                                         const SensorSample *sample)
{
    SensorUpdateResult result = {false, SENSOR_STATE_UNKNOWN,
                                 SENSOR_STATE_UNKNOWN};
    uint32_t elapsed_ms = 0u;
    bool failure_limit_reached = false;
    bool timeout_reached = false;
    bool sample_is_valid = false;

    if ((sensor == NULL) || (sample == NULL))
    {
        return result;
    }

    result.previous_state = sensor->state;

    sample_is_valid = sample->read_ok && isfinite(sample->value);

    if (sample_is_valid)
    {
        sensor->value = sample->value;
        sensor->last_good_timestamp_ms = sample->timestamp_ms;
        sensor->consecutive_failures = 0u;
        sensor->has_good_sample = true;
        sensor->state = evaluate_value(sensor, sample->value);
    }
    else
    {
        if (sensor->consecutive_failures < UINT8_MAX)
        {
            sensor->consecutive_failures++;
        }

        failure_limit_reached =
            (sensor->config.failures_before_stale > 0u) &&
            (sensor->consecutive_failures >=
             sensor->config.failures_before_stale);

        if (sensor->has_good_sample)
        {
            elapsed_ms =
                sample->timestamp_ms - sensor->last_good_timestamp_ms;
            timeout_reached =
                (sensor->config.stale_timeout_ms > 0u) &&
                (elapsed_ms >= sensor->config.stale_timeout_ms);
        }

        if (failure_limit_reached || timeout_reached)
        {
            sensor->state = SENSOR_STATE_STALE;
        }
    }

    result.current_state = sensor->state;
    result.state_changed = (result.previous_state != result.current_state);
    return result;
}

const char *sensor_state_string(SensorState state)
{
    switch (state)
    {
        case SENSOR_STATE_UNKNOWN:
            return "UNKNOWN";
        case SENSOR_STATE_NORMAL:
            return "NORMAL";
        case SENSOR_STATE_WARNING:
            return "WARNING";
        case SENSOR_STATE_CRITICAL:
            return "CRITICAL";
        case SENSOR_STATE_STALE:
            return "STALE";
        default:
            return "INVALID";
    }
}
