#include "mini_bmc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static unsigned int tests_run = 0u;
static unsigned int tests_failed = 0u;

#define CHECK(condition)                                                     \
    do                                                                       \
    {                                                                        \
        if (!(condition))                                                    \
        {                                                                    \
            (void)printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__,           \
                         #condition);                                        \
            return false;                                                    \
        }                                                                    \
    } while (0)

static bool test_high_threshold_hysteresis(void)
{
    Sensor sensor;
    SensorConfig config = {
        "cpu_temp", "C", SENSOR_HIGH_IS_BAD,
        85.0f, 90.0f, 5.0f, 2u, 3000u};
    SensorSample sample = {true, 88.0f, 0u};

    sensor_init(&sensor, &config);
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_WARNING);

    sample.value = 90.0f;
    sample.timestamp_ms = 1000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_CRITICAL);

    sample.value = 89.0f;
    sample.timestamp_ms = 2000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_CRITICAL);

    sample.value = 85.0f;
    sample.timestamp_ms = 3000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_WARNING);

    sample.value = 80.0f;
    sample.timestamp_ms = 4000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_NORMAL);
    return true;
}

static bool test_low_threshold_hysteresis(void)
{
    Sensor sensor;
    SensorConfig config = {
        "fan_rpm", "RPM", SENSOR_LOW_IS_BAD,
        2000.0f, 1000.0f, 300.0f, 2u, 3000u};
    SensorSample sample = {true, 900.0f, 0u};

    sensor_init(&sensor, &config);
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_CRITICAL);

    sample.value = 1100.0f;
    sample.timestamp_ms = 1000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_CRITICAL);

    sample.value = 1300.0f;
    sample.timestamp_ms = 2000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_WARNING);

    sample.value = 2200.0f;
    sample.timestamp_ms = 3000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_WARNING);

    sample.value = 2300.0f;
    sample.timestamp_ms = 4000u;
    (void)sensor_process_sample(&sensor, &sample);
    CHECK(sensor.state == SENSOR_STATE_NORMAL);
    return true;
}

static bool test_stale_detection_and_recovery(void)
{
    Sensor sensor;
    SensorConfig config = {
        "fan_rpm", "RPM", SENSOR_LOW_IS_BAD,
        2000.0f, 1000.0f, 300.0f, 2u, 3000u};
    SensorSample normal = {true, 5000.0f, 0u};
    SensorSample first_failure = {false, 0.0f, 1000u};
    SensorSample second_failure = {false, 0.0f, 3500u};
    SensorSample recovered = {true, 5000.0f, 5000u};

    sensor_init(&sensor, &config);
    (void)sensor_process_sample(&sensor, &normal);
    CHECK(sensor.state == SENSOR_STATE_NORMAL);

    (void)sensor_process_sample(&sensor, &first_failure);
    CHECK(sensor.state == SENSOR_STATE_NORMAL);
    CHECK(sensor.consecutive_failures == 1u);

    (void)sensor_process_sample(&sensor, &second_failure);
    CHECK(sensor.state == SENSOR_STATE_STALE);
    CHECK(sensor.consecutive_failures == 2u);

    (void)sensor_process_sample(&sensor, &recovered);
    CHECK(sensor.state == SENSOR_STATE_NORMAL);
    CHECK(sensor.consecutive_failures == 0u);
    return true;
}

static bool test_non_finite_reading_is_rejected(void)
{
    Sensor sensor;
    SensorConfig config = {
        "cpu_temp", "C", SENSOR_HIGH_IS_BAD,
        85.0f, 90.0f, 5.0f, 1u, 3000u};
    SensorSample invalid = {true, NAN, 0u};

    sensor_init(&sensor, &config);
    (void)sensor_process_sample(&sensor, &invalid);
    CHECK(sensor.state == SENSOR_STATE_STALE);
    CHECK(!sensor.has_good_sample);
    CHECK(sensor.consecutive_failures == 1u);
    return true;
}

static bool test_transition_only_logging(void)
{
    PlatformMonitor monitor;
    SensorSample cpu_normal = {true, 60.0f, 0u};
    SensorSample fan_normal = {true, 5000.0f, 0u};
    SensorSample cpu_critical = {true, 90.0f, 1000u};
    SensorSample cpu_still_critical = {true, 91.0f, 2000u};
    SensorSample cpu_hysteresis_hold = {true, 89.0f, 3000u};
    SensorSample cpu_recover = {true, 84.0f, 4000u};

    platform_monitor_init(&monitor);
    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_normal);
    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &fan_normal);
    CHECK(monitor.event_log.count == 2u);

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_critical);
    CHECK(monitor.event_log.count == 3u);

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_still_critical);
    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_hysteresis_hold);
    CHECK(monitor.event_log.count == 3u);

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_recover);
    CHECK(monitor.event_log.count == 4u);
    return true;
}

static bool test_ring_buffer_overwrites_oldest(void)
{
    EventLog log;
    EventEntry entry = {0};
    size_t index = 0u;
    const EventEntry *oldest = NULL;
    const EventEntry *newest = NULL;

    event_log_init(&log);
    entry.code = EVENT_TEST_INJECTED;
    entry.severity = EVENT_SEVERITY_WARNING;
    (void)strncpy(entry.source, "test", sizeof(entry.source) - 1u);

    for (index = 0u; index < (MINI_BMC_EVENT_CAPACITY + 3u); index++)
    {
        entry.timestamp_ms = (uint32_t)index;
        (void)event_log_append(&log, &entry);
    }

    oldest = event_log_get(&log, 0u);
    newest = event_log_get(&log, MINI_BMC_EVENT_CAPACITY - 1u);
    CHECK(log.count == MINI_BMC_EVENT_CAPACITY);
    CHECK(log.overwritten_count == 3u);
    CHECK(oldest != NULL);
    CHECK(newest != NULL);
    CHECK(oldest->id == 4u);
    CHECK(newest->id == 11u);
    CHECK(event_log_get(&log, MINI_BMC_EVENT_CAPACITY) == NULL);
    return true;
}

static bool test_power_interlock(void)
{
    PlatformMonitor monitor;
    SensorSample cpu_normal = {true, 60.0f, 0u};
    SensorSample fan_normal = {true, 5000.0f, 0u};
    SensorSample fan_failure_one = {false, 0.0f, 1000u};
    SensorSample fan_failure_two = {false, 0.0f, 3500u};

    platform_monitor_init(&monitor);
    CHECK(monitor.overall_health == HEALTH_CRITICAL);
    CHECK((monitor.health_flags &
           HEALTH_FLAG_SENSOR_UNAVAILABLE) != 0u);
    CHECK(!platform_monitor_request_power_on(&monitor, 50u));

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_CPU_TEMP, &cpu_normal);
    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &fan_normal);

    CHECK(platform_monitor_request_power_on(&monitor, 100u));
    CHECK(monitor.power_state == HOST_POWER_ON);
    platform_monitor_power_off(&monitor, 200u);
    CHECK(monitor.power_state == HOST_POWER_OFF);

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &fan_failure_one);
    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &fan_failure_two);
    CHECK(monitor.overall_health == HEALTH_CRITICAL);
    CHECK((monitor.health_flags &
           HEALTH_FLAG_SENSOR_UNAVAILABLE) != 0u);
    CHECK(!platform_monitor_request_power_on(&monitor, 3600u));
    CHECK(monitor.power_state == HOST_POWER_OFF);
    return true;
}

static bool test_invalid_inputs_are_rejected(void)
{
    PlatformMonitor monitor;
    SensorSample sample = {true, 10.0f, 0u};

    platform_monitor_init(&monitor);
    CHECK(event_log_append(NULL, NULL) == 0u);
    CHECK(event_log_get(NULL, 0u) == NULL);
    CHECK(!platform_monitor_update_sensor(
        &monitor, (SensorId)MINI_BMC_SENSOR_COUNT, &sample));
    CHECK(!platform_monitor_update_sensor(NULL, SENSOR_CPU_TEMP, &sample));
    CHECK(!platform_monitor_request_power_on(NULL, 0u));
    return true;
}

static void run_test(const char *name, bool (*test_function)(void))
{
    bool passed = false;

    tests_run++;
    passed = test_function();
    (void)printf("[%s] %s\n", passed ? "PASS" : "FAIL", name);

    if (!passed)
    {
        tests_failed++;
    }
}

int main(void)
{
    run_test("high threshold hysteresis", test_high_threshold_hysteresis);
    run_test("low threshold hysteresis", test_low_threshold_hysteresis);
    run_test("stale detection and recovery",
             test_stale_detection_and_recovery);
    run_test("non-finite reading rejected",
             test_non_finite_reading_is_rejected);
    run_test("transition-only event logging",
             test_transition_only_logging);
    run_test("ring buffer overwrites oldest",
             test_ring_buffer_overwrites_oldest);
    run_test("power-on health interlock", test_power_interlock);
    run_test("invalid inputs rejected", test_invalid_inputs_are_rejected);

    (void)printf("\nTests: %u run, %u failed\n",
                 tests_run, tests_failed);
    return tests_failed == 0u ? 0 : 1;
}
