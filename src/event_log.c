#include "mini_bmc.h"

#include <string.h>

void event_log_init(EventLog *log)
{
    if (log == NULL)
    {
        return;
    }

    (void)memset(log, 0, sizeof(*log));
    log->next_id = 1u;
}

uint32_t event_log_append(EventLog *log, const EventEntry *entry)
{
    size_t write_index = 0u;

    if ((log == NULL) || (entry == NULL))
    {
        return 0u;
    }

    if (log->count < MINI_BMC_EVENT_CAPACITY)
    {
        write_index =
            (log->head + log->count) % MINI_BMC_EVENT_CAPACITY;
        log->count++;
    }
    else
    {
        write_index = log->head;
        log->head = (log->head + 1u) % MINI_BMC_EVENT_CAPACITY;
        log->overwritten_count++;
    }

    log->entries[write_index] = *entry;
    log->entries[write_index].id = log->next_id;
    log->next_id++;
    return log->entries[write_index].id;
}

const EventEntry *event_log_get(const EventLog *log, size_t oldest_index)
{
    size_t entry_index = 0u;

    if ((log == NULL) || (oldest_index >= log->count))
    {
        return NULL;
    }

    entry_index =
        (log->head + oldest_index) % MINI_BMC_EVENT_CAPACITY;
    return &log->entries[entry_index];
}

const char *event_code_string(EventCode code)
{
    switch (code)
    {
        case EVENT_SENSOR_STATE_CHANGED:
            return "SENSOR_STATE_CHANGED";
        case EVENT_POWER_ON_ALLOWED:
            return "POWER_ON_ALLOWED";
        case EVENT_POWER_ON_BLOCKED:
            return "POWER_ON_BLOCKED";
        case EVENT_POWERED_OFF:
            return "POWERED_OFF";
        case EVENT_TEST_INJECTED:
            return "TEST_INJECTED";
        default:
            return "INVALID_EVENT";
    }
}

const char *event_severity_string(EventSeverity severity)
{
    switch (severity)
    {
        case EVENT_SEVERITY_INFO:
            return "INFO";
        case EVENT_SEVERITY_WARNING:
            return "WARNING";
        case EVENT_SEVERITY_CRITICAL:
            return "CRITICAL";
        default:
            return "INVALID";
    }
}
