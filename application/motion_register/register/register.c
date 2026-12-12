#include "register.h"

#include <inttypes.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"
#include "esp_log.h"
#include "file_system.h"

#define HISTOGRAM_PATH "motion_histogram.json"

static const char *TAG = "motion_register_store";

static motion_register_histogram_t s_histogram;
static bool                        s_histogram_dirty;
static bool                        s_initialized;

static esp_err_t read_json_file(const char *path, cJSON **root)
{
    uint8_t *contents = NULL;
    size_t   contents_size = 0;
    esp_err_t err = file_system_read_file(path, &contents, &contents_size);
    if (err != ESP_OK)
    {
        return err;
    }

    *root = cJSON_ParseWithLength((const char *)contents, contents_size);
    free(contents);
    return *root == NULL ? ESP_ERR_INVALID_RESPONSE : ESP_OK;
}

static esp_err_t write_json_file(const char *path, const cJSON *root)
{
    char *contents = cJSON_PrintUnformatted(root);
    if (contents == NULL)
    {
        return ESP_ERR_NO_MEM;
    }

    size_t contents_size = strlen(contents);
    esp_err_t err = file_system_write_file(path, contents, contents_size);
    cJSON_free(contents);
    return err;
}

static bool json_integer_in_range(const cJSON *item, double minimum, double maximum)
{
    return cJSON_IsNumber(item) && isfinite(item->valuedouble)
           && item->valuedouble >= minimum && item->valuedouble <= maximum
           && floor(item->valuedouble) == item->valuedouble;
}

static esp_err_t parse_histogram(const cJSON *root, motion_register_histogram_t *histogram)
{
    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "version");
    const cJSON *days = cJSON_GetObjectItemCaseSensitive(root, "days");
    const cJSON *last_counted = cJSON_GetObjectItemCaseSensitive(root, "last_counted");
    const cJSON *last_date = cJSON_GetObjectItemCaseSensitive(root, "last_date");
    const cJSON *slots = cJSON_GetObjectItemCaseSensitive(root, "slots");

    if (!json_integer_in_range(version, 1, 1) || !json_integer_in_range(days, 0, UINT16_MAX)
        || !json_integer_in_range(last_counted, -1, INT64_MAX) || !cJSON_IsString(last_date)
        || (last_date->valuestring[0] != '\0' && strlen(last_date->valuestring) != 10)
        || !cJSON_IsArray(slots)
        || cJSON_GetArraySize(slots) != MOTION_REGISTER_HISTOGRAM_SLOT_COUNT)
    {
        return ESP_ERR_INVALID_RESPONSE;
    }

    int year = 0;
    int month = 0;
    int day = 0;
    char trailing = '\0';
    if (last_date->valuestring[0] != '\0')
    {
        if (sscanf(last_date->valuestring, "%4d-%2d-%2d%c", &year, &month, &day, &trailing) != 3
            || month < 1 || month > 12 || day < 1 || day > 31)
        {
            return ESP_ERR_INVALID_RESPONSE;
        }
        static const int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
        int max_day = days_in_month[month - 1];
        bool leap_year = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
        if (month == 2 && leap_year)
        {
            max_day = 29;
        }
        if (day > max_day || last_date->valuestring[4] != '-'
            || last_date->valuestring[7] != '-')
        {
            return ESP_ERR_INVALID_RESPONSE;
        }
    }

    histogram->days = (uint16_t)days->valueint;
    histogram->last_counted = (int64_t)last_counted->valuedouble;
    strlcpy(histogram->last_date, last_date->valuestring, sizeof(histogram->last_date));

    for (int index = 0; index < MOTION_REGISTER_HISTOGRAM_SLOT_COUNT; ++index)
    {
        const cJSON *slot = cJSON_GetArrayItem(slots, index);
        if (!json_integer_in_range(slot, 0, UINT16_MAX))
        {
            return ESP_ERR_INVALID_RESPONSE;
        }
        histogram->slots[index] = (uint16_t)slot->valueint;
    }
    return ESP_OK;
}

static esp_err_t load_histogram(motion_register_histogram_t *histogram)
{
    cJSON   *root = NULL;
    esp_err_t err = read_json_file(HISTOGRAM_PATH, &root);
    if (err != ESP_OK)
    {
        if (err == ESP_ERR_INVALID_RESPONSE || err == ESP_ERR_INVALID_SIZE)
        {
            esp_err_t preserve_err = file_system_preserve_corrupt_file(HISTOGRAM_PATH);
            if (preserve_err != ESP_OK)
            {
                return preserve_err;
            }
        }
        return err;
    }

    err = parse_histogram(root, histogram);
    cJSON_Delete(root);
    if (err == ESP_ERR_INVALID_RESPONSE)
    {
        esp_err_t preserve_err = file_system_preserve_corrupt_file(HISTOGRAM_PATH);
        if (preserve_err != ESP_OK)
        {
            return preserve_err;
        }
    }
    return err;
}

static esp_err_t save_histogram(const motion_register_histogram_t *histogram)
{
    cJSON *root = cJSON_CreateObject();
    cJSON *slots = cJSON_CreateArray();
    if (root == NULL || slots == NULL)
    {
        cJSON_Delete(root);
        cJSON_Delete(slots);
        return ESP_ERR_NO_MEM;
    }

    bool allocation_failed =
        !cJSON_AddNumberToObject(root, "version", 1)
        || !cJSON_AddNumberToObject(root, "days", histogram->days)
        || !cJSON_AddStringToObject(root, "last_date", histogram->last_date)
        || !cJSON_AddNumberToObject(root, "last_counted", (double)histogram->last_counted);
    for (int index = 0; !allocation_failed && index < MOTION_REGISTER_HISTOGRAM_SLOT_COUNT; ++index)
    {
        cJSON *slot = cJSON_CreateNumber(histogram->slots[index]);
        if (slot == NULL || !cJSON_AddItemToArray(slots, slot))
        {
            cJSON_Delete(slot);
            allocation_failed = true;
        }
    }
    if (allocation_failed || !cJSON_AddItemToObject(root, "slots", slots))
    {
        cJSON_Delete(slots);
        cJSON_Delete(root);
        return ESP_ERR_NO_MEM;
    }

    esp_err_t err = write_json_file(HISTOGRAM_PATH, root);
    cJSON_Delete(root);
    return err;
}

static bool is_leap_year(int year)
{
    return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

static int days_in_month(int year, int month)
{
    static const int days[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (month < 1 || month > 12)
    {
        return 0;
    }
    if (month == 2 && is_leap_year(year))
    {
        return 29;
    }
    return days[month - 1];
}

static bool parse_date(const char *date, int *year, int *month, int *day)
{
    char trailing = '\0';
    if (sscanf(date, "%4d-%2d-%2d%c", year, month, day, &trailing) != 3 || *month < 1
        || *month > 12 || *day < 1 || *day > days_in_month(*year, *month))
    {
        return false;
    }
    return true;
}

static int64_t civil_day_number(int year, unsigned int month, unsigned int day)
{
    year -= month <= 2;
    int era = (year >= 0 ? year : year - 399) / 400;
    unsigned int year_of_era = (unsigned int)(year - era * 400);
    unsigned int adjusted_month = month > 2 ? month - 3 : month + 9;
    unsigned int day_of_year = (153 * adjusted_month + 2) / 5 + day - 1;
    unsigned int day_of_era =
        year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return (int64_t)era * 146097 + day_of_era;
}

static esp_err_t update_day_count(const struct tm *local_time, bool *changed)
{
    char current_date[sizeof(s_histogram.last_date)];
    if (strftime(current_date, sizeof(current_date), "%Y-%m-%d", local_time) == 0)
    {
        ESP_LOGE(TAG, "Could not format local date");
        return ESP_FAIL;
    }

    if (s_histogram.last_date[0] == '\0')
    {
        if (s_histogram.days < UINT16_MAX)
        {
            s_histogram.days++;
        }
        strcpy(s_histogram.last_date, current_date);
        *changed = true;
        return ESP_OK;
    }

    int last_year;
    int last_month;
    int last_day;
    if (!parse_date(s_histogram.last_date, &last_year, &last_month, &last_day))
    {
        ESP_LOGE(TAG, "Invalid stored local date: %s", s_histogram.last_date);
        return ESP_ERR_INVALID_RESPONSE;
    }

    int64_t previous_day =
        civil_day_number(last_year, (unsigned int)last_month, (unsigned int)last_day);
    int64_t current_day = civil_day_number(local_time->tm_year + 1900,
                                           (unsigned int)local_time->tm_mon + 1,
                                           (unsigned int)local_time->tm_mday);
    if (current_day < previous_day)
    {
        ESP_LOGW(TAG, "Local date moved backwards from %s to %s", s_histogram.last_date,
                 current_date);
        return ESP_OK;
    }
    if (current_day == previous_day)
    {
        return ESP_OK;
    }

    uint64_t new_days = (uint64_t)s_histogram.days + (uint64_t)(current_day - previous_day);
    s_histogram.days = new_days > UINT16_MAX ? UINT16_MAX : (uint16_t)new_days;
    strcpy(s_histogram.last_date, current_date);
    *changed = true;
    return ESP_OK;
}

static esp_err_t update_histogram(time_t utc_time, bool motion_active)
{
    struct tm local_time;
    if (localtime_r(&utc_time, &local_time) == NULL)
    {
        ESP_LOGE(TAG, "Could not convert UTC timestamp to local time");
        return ESP_FAIL;
    }

    bool changed = false;
    esp_err_t err = update_day_count(&local_time, &changed);
    if (err != ESP_OK)
    {
        return err;
    }

    if (motion_active)
    {
        int64_t slot_number = (int64_t)utc_time / 600;
        if (slot_number < s_histogram.last_counted)
        {
            ESP_LOGW(TAG, "Ignoring out-of-order motion time bucket: %" PRId64
                          " < %" PRId64,
                     slot_number, s_histogram.last_counted);
        }
        else if (slot_number > s_histogram.last_counted)
        {
            int index = local_time.tm_hour * 6 + local_time.tm_min / 10;
            if (index < 0 || index >= MOTION_REGISTER_HISTOGRAM_SLOT_COUNT)
            {
                ESP_LOGE(TAG, "Invalid local histogram index: %d", index);
                return ESP_ERR_INVALID_RESPONSE;
            }

            if (s_histogram.slots[index] < UINT16_MAX)
            {
                s_histogram.slots[index]++;
            }
            else
            {
                ESP_LOGW(TAG, "Histogram slot %d is saturated", index);
            }
            s_histogram.last_counted = slot_number;
            changed = true;
        }
    }

    if (changed)
    {
        s_histogram_dirty = true;
    }
    if (s_histogram_dirty)
    {
        err = save_histogram(&s_histogram);
        if (err == ESP_OK)
        {
            s_histogram_dirty = false;
        }
        else
        {
            ESP_LOGE(TAG, "Could not persist motion histogram: %s", esp_err_to_name(err));
        }
    }
    return err;
}

esp_err_t motion_register_store_init(void)
{
    if (s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }

    esp_err_t err = load_histogram(&s_histogram);
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND && err != ESP_ERR_INVALID_RESPONSE
        && err != ESP_ERR_INVALID_SIZE)
    {
        return err;
    }
    if (err != ESP_OK)
    {
        if (err == ESP_ERR_NOT_FOUND)
        {
            ESP_LOGI(TAG, "No histogram exists yet; creating an empty one");
        }
        else
        {
            ESP_LOGW(TAG, "Invalid histogram was preserved; creating a new one");
        }

        memset(&s_histogram, 0, sizeof(s_histogram));
        s_histogram.last_counted = -1;
        err = save_histogram(&s_histogram);
        if (err != ESP_OK)
        {
            return err;
        }
    }

    s_initialized = true;
    return ESP_OK;
}

esp_err_t motion_register_record_motion(time_t utc_time)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }
    return update_histogram(utc_time, true);
}

esp_err_t motion_register_refresh_day(time_t utc_time)
{
    if (!s_initialized)
    {
        return ESP_ERR_INVALID_STATE;
    }
    return update_histogram(utc_time, false);
}
