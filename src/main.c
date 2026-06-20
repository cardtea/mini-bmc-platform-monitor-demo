#include "mini_bmc.h"

#include <stdio.h>
#include <string.h>

static void print_divider(const char *title)
{
    (void)printf("\n=== %s ===\n", title);
}

static void print_status(const PlatformMonitor *monitor)
{
    const Sensor *cpu = &monitor->sensors[SENSOR_CPU_TEMP];
    const Sensor *fan = &monitor->sensors[SENSOR_FAN_RPM];

    (void)printf("CPU: %7.1f %-3s state=%-8s failures=%u\n",
                 (double)cpu->value, cpu->config.unit,
                 sensor_state_string(cpu->state),
                 (unsigned int)cpu->consecutive_failures);
    (void)printf("Fan: %7.1f %-3s state=%-8s failures=%u\n",
                 (double)fan->value, fan->config.unit,
                 sensor_state_string(fan->state),
                 (unsigned int)fan->consecutive_failures);
    (void)printf("Health: %-8s flags=0x%02X  Host power: %s\n",
                 overall_health_string(monitor->overall_health),
                 (unsigned int)monitor->health_flags,
                 power_state_string(monitor->power_state));
}

static void print_events(const EventLog *log)
{
    size_t index = 0u;

    (void)printf("\nEvent log: count=%u overwritten=%u\n",
                 (unsigned int)log->count,
                 (unsigned int)log->overwritten_count);

    for (index = 0u; index < log->count; index++)
    {
        const EventEntry *entry = event_log_get(log, index);

        if (entry == NULL)
        {
            continue;
        }

        (void)printf("#%02u t=%-5u %-8s %-22s src=%-12s",
                     (unsigned int)entry->id,
                     (unsigned int)entry->timestamp_ms,
                     event_severity_string(entry->severity),
                     event_code_string(entry->code),
                     entry->source);

        if (entry->code == EVENT_SENSOR_STATE_CHANGED)
        {
            (void)printf(" %s -> %s value=%.1f",
                         sensor_state_string(entry->previous_state),
                         sensor_state_string(entry->current_state),
                         (double)entry->value);
        }
        else
        {
            (void)printf(" health_flags=0x%02X",
                         (unsigned int)entry->health_flags);
        }

        (void)printf("\n");
    }
}

static void seed_normal_readings(PlatformMonitor *monitor)
{
    SensorSample cpu = {true, 60.0f, 0u};
    SensorSample fan = {true, 5000.0f, 0u};

    (void)platform_monitor_update_sensor(monitor, SENSOR_CPU_TEMP, &cpu);
    (void)platform_monitor_update_sensor(monitor, SENSOR_FAN_RPM, &fan);
}

static void run_overtemp_scenario(void)
{
    static const float values[] =
        {88.0f, 90.0f, 89.0f, 91.0f, 88.0f, 90.0f, 86.0f, 84.0f};
    PlatformMonitor monitor;
    bool naive_critical = false;
    bool hysteresis_critical = false;
    unsigned int naive_transitions = 0u;
    unsigned int hysteresis_transitions = 0u;
    size_t index = 0u;

    platform_monitor_init(&monitor);
    seed_normal_readings(&monitor);
    print_divider("Fault injection 1: threshold noise");

    for (index = 0u; index < (sizeof(values) / sizeof(values[0])); index++)
    {
        SensorSample sample = {
            true, values[index], (uint32_t)((index + 1u) * 1000u)};
        bool next_naive = values[index] >= 90.0f;
        bool next_hysteresis = false;

        if (next_naive != naive_critical)
        {
            naive_transitions++;
            naive_critical = next_naive;
        }

        (void)platform_monitor_update_sensor(
            &monitor, SENSOR_CPU_TEMP, &sample);
        next_hysteresis =
            monitor.sensors[SENSOR_CPU_TEMP].state ==
            SENSOR_STATE_CRITICAL;

        if (next_hysteresis != hysteresis_critical)
        {
            hysteresis_transitions++;
            hysteresis_critical = next_hysteresis;
        }

        (void)printf("t=%-4u temp=%5.1f state=%-8s\n",
                     (unsigned int)sample.timestamp_ms,
                     (double)sample.value,
                     sensor_state_string(
                         monitor.sensors[SENSOR_CPU_TEMP].state));
    }

    (void)printf("Critical-mode transitions: single threshold=%u, "
                 "with hysteresis=%u\n",
                 naive_transitions, hysteresis_transitions);
    (void)printf("Repeated critical samples create no duplicate events; "
                 "only state changes are logged.\n");
    print_events(&monitor.event_log);
}

static void run_stale_and_power_scenario(void)
{
    PlatformMonitor monitor;
    SensorSample first_failure = {false, 0.0f, 1000u};
    SensorSample second_failure = {false, 0.0f, 3500u};
    bool power_allowed = false;

    platform_monitor_init(&monitor);
    seed_normal_readings(&monitor);
    print_divider("Fault injection 2: stale fan sensor");
    print_status(&monitor);

    power_allowed = platform_monitor_request_power_on(&monitor, 100u);
    (void)printf("Baseline power-on request: %s\n",
                 power_allowed ? "ALLOWED" : "BLOCKED");
    platform_monitor_power_off(&monitor, 200u);

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &first_failure);
    (void)printf("After first failed read: state=%s (last value retained)\n",
                 sensor_state_string(
                     monitor.sensors[SENSOR_FAN_RPM].state));

    (void)platform_monitor_update_sensor(
        &monitor, SENSOR_FAN_RPM, &second_failure);
    (void)printf("After retry limit/timeout: state=%s\n",
                 sensor_state_string(
                     monitor.sensors[SENSOR_FAN_RPM].state));

    power_allowed = platform_monitor_request_power_on(&monitor, 3600u);
    (void)printf("Power-on with stale sensor: %s\n",
                 power_allowed ? "ALLOWED" : "BLOCKED");
    print_status(&monitor);
    print_events(&monitor.event_log);
}

static void run_ring_buffer_scenario(void)
{
    EventLog log;
    EventEntry entry = {0};
    size_t index = 0u;

    event_log_init(&log);
    entry.code = EVENT_TEST_INJECTED;
    entry.severity = EVENT_SEVERITY_WARNING;
    (void)strncpy(entry.source, "fault_injector",
                  sizeof(entry.source) - 1u);

    print_divider("Boundary test: event log wraparound");

    for (index = 0u; index < (MINI_BMC_EVENT_CAPACITY + 3u); index++)
    {
        entry.timestamp_ms = (uint32_t)(index * 10u);
        entry.value = (float)index;
        (void)event_log_append(&log, &entry);
    }

    print_events(&log);
    (void)printf("Policy: overwrite oldest. Expected retained IDs: 4..11; "
                 "actual: %u..%u\n",
                 (unsigned int)event_log_get(&log, 0u)->id,
                 (unsigned int)event_log_get(
                     &log, MINI_BMC_EVENT_CAPACITY - 1u)->id);
}

static void print_usage(const char *program)
{
    (void)printf("Usage: %s [all|overtemp|stale|ring]\n", program);
}

int main(int argc, char **argv)
{
    const char *scenario = "all";

    if (argc > 2)
    {
        print_usage(argv[0]);
        return 2;
    }

    if (argc == 2)
    {
        scenario = argv[1];
    }

    if ((strcmp(scenario, "all") == 0) ||
        (strcmp(scenario, "overtemp") == 0))
    {
        run_overtemp_scenario();
    }

    if ((strcmp(scenario, "all") == 0) ||
        (strcmp(scenario, "stale") == 0))
    {
        run_stale_and_power_scenario();
    }

    if ((strcmp(scenario, "all") == 0) ||
        (strcmp(scenario, "ring") == 0))
    {
        run_ring_buffer_scenario();
    }

    if ((strcmp(scenario, "all") != 0) &&
        (strcmp(scenario, "overtemp") != 0) &&
        (strcmp(scenario, "stale") != 0) &&
        (strcmp(scenario, "ring") != 0))
    {
        print_usage(argv[0]);
        return 2;
    }

    return 0;
}
