#include "file_system.h"

#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "esp_littlefs.h"
#include "esp_log.h"

#define STORAGE_MOUNT_PATH "/littlefs"
#define STORAGE_PARTITION_LABEL "littlefs"

static const char *TAG = "file_system";
static bool        s_mounted;

static esp_err_t resolve_path(const char *relative_path, char *resolved_path, size_t path_size)
{
    if (relative_path == NULL || relative_path[0] == '\0' || relative_path[0] == '/'
        || resolved_path == NULL || path_size == 0)
    {
        return ESP_ERR_INVALID_ARG;
    }

    const char *segment = relative_path;
    while (*segment != '\0')
    {
        const char *separator = strchr(segment, '/');
        size_t segment_size = separator == NULL ? strlen(segment) : (size_t)(separator - segment);
        if (segment_size == 0 || (segment_size == 1 && segment[0] == '.')
            || (segment_size == 2 && segment[0] == '.' && segment[1] == '.'))
        {
            return ESP_ERR_INVALID_ARG;
        }
        if (separator == NULL)
        {
            break;
        }
        if (separator[1] == '\0')
        {
            return ESP_ERR_INVALID_ARG;
        }
        segment = separator + 1;
    }

    int length = snprintf(resolved_path, path_size, "%s/%s", STORAGE_MOUNT_PATH, relative_path);
    if (length < 0 || (size_t)length >= path_size)
    {
        return ESP_ERR_INVALID_SIZE;
    }
    return ESP_OK;
}

esp_err_t file_system_init(void)
{
    if (s_mounted)
    {
        return ESP_OK;
    }

    const esp_vfs_littlefs_conf_t config = {
        .base_path = STORAGE_MOUNT_PATH,
        .partition_label = STORAGE_PARTITION_LABEL,
        .format_if_mount_failed = true,
        .dont_mount = false,
        .grow_on_mount = false,
    };
    esp_err_t err = esp_vfs_littlefs_register(&config);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "LittleFS mount failed: %s", esp_err_to_name(err));
        return err;
    }

    size_t total_bytes = 0;
    size_t used_bytes = 0;
    err = esp_littlefs_info(STORAGE_PARTITION_LABEL, &total_bytes, &used_bytes);
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "Could not query LittleFS usage: %s", esp_err_to_name(err));
        esp_vfs_littlefs_unregister(STORAGE_PARTITION_LABEL);
        return err;
    }

    ESP_LOGI(TAG, "LittleFS mounted: %u/%u bytes used", (unsigned)used_bytes,
             (unsigned)total_bytes);
    s_mounted = true;
    return ESP_OK;
}

esp_err_t file_system_read_file(const char *path, uint8_t **contents, size_t *contents_size)
{
    if (!s_mounted)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (path == NULL || contents == NULL || contents_size == NULL)
    {
        return ESP_ERR_INVALID_ARG;
    }
    *contents = NULL;
    *contents_size = 0;

    char      resolved_path[128];
    esp_err_t err = resolve_path(path, resolved_path, sizeof(resolved_path));
    if (err != ESP_OK)
    {
        return err;
    }

    FILE *file = fopen(resolved_path, "rb");
    if (file == NULL)
    {
        return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
    }

    if (fseek(file, 0, SEEK_END) != 0)
    {
        fclose(file);
        return ESP_FAIL;
    }
    long file_size = ftell(file);
    if (file_size < 0 || file_size > FILE_SYSTEM_MAX_FILE_BYTES)
    {
        fclose(file);
        return ESP_ERR_INVALID_SIZE;
    }
    if (fseek(file, 0, SEEK_SET) != 0)
    {
        fclose(file);
        return ESP_FAIL;
    }

    uint8_t *buffer = calloc((size_t)file_size + 1, 1);
    if (buffer == NULL)
    {
        fclose(file);
        return ESP_ERR_NO_MEM;
    }
    size_t read_size = fread(buffer, 1, (size_t)file_size, file);
    bool   read_failed = ferror(file) != 0;
    bool   close_failed = fclose(file) != 0;
    if (read_failed || close_failed || read_size != (size_t)file_size)
    {
        free(buffer);
        return ESP_FAIL;
    }

    *contents = buffer;
    *contents_size = read_size;
    return ESP_OK;
}

esp_err_t file_system_write_file(const char *path, const void *contents, size_t contents_size)
{
    if (!s_mounted)
    {
        return ESP_ERR_INVALID_STATE;
    }
    if (path == NULL || (contents == NULL && contents_size > 0))
    {
        return ESP_ERR_INVALID_ARG;
    }
    if (contents_size > FILE_SYSTEM_MAX_FILE_BYTES)
    {
        return ESP_ERR_INVALID_SIZE;
    }

    char      resolved_path[128];
    esp_err_t err = resolve_path(path, resolved_path, sizeof(resolved_path));
    if (err != ESP_OK)
    {
        return err;
    }

    char temporary_path[128];
    int  length = snprintf(temporary_path, sizeof(temporary_path), "%s.tmp", resolved_path);
    if (length < 0 || (size_t)length >= sizeof(temporary_path))
    {
        return ESP_ERR_INVALID_SIZE;
    }

    FILE *file = fopen(temporary_path, "wb");
    if (file == NULL)
    {
        ESP_LOGE(TAG, "Could not open %s: errno %d", temporary_path, errno);
        return ESP_FAIL;
    }

    bool write_failed =
        contents_size > 0 && fwrite(contents, 1, contents_size, file) != contents_size;
    if (!write_failed && fflush(file) != 0)
    {
        write_failed = true;
    }
    if (!write_failed && fsync(fileno(file)) != 0)
    {
        write_failed = true;
    }
    if (fclose(file) != 0)
    {
        write_failed = true;
    }
    if (write_failed)
    {
        ESP_LOGE(TAG, "Could not flush %s: errno %d", temporary_path, errno);
        return ESP_FAIL;
    }
    if (rename(temporary_path, resolved_path) != 0)
    {
        ESP_LOGE(TAG, "Could not replace %s: errno %d", resolved_path, errno);
        return ESP_FAIL;
    }
    return ESP_OK;
}

esp_err_t file_system_preserve_corrupt_file(const char *path)
{
    if (!s_mounted)
    {
        return ESP_ERR_INVALID_STATE;
    }

    char      resolved_path[128];
    esp_err_t err = resolve_path(path, resolved_path, sizeof(resolved_path));
    if (err != ESP_OK)
    {
        return err;
    }

    char backup_path[128];
    for (unsigned int index = 1; index <= 100; ++index)
    {
        int length =
            snprintf(backup_path, sizeof(backup_path), "%s.corrupt.%u", resolved_path, index);
        if (length < 0 || (size_t)length >= sizeof(backup_path))
        {
            return ESP_ERR_INVALID_SIZE;
        }
        if (access(backup_path, F_OK) == 0)
        {
            continue;
        }
        if (rename(resolved_path, backup_path) != 0)
        {
            ESP_LOGE(TAG, "Could not preserve corrupt file %s: errno %d", resolved_path, errno);
            return ESP_FAIL;
        }
        ESP_LOGW(TAG, "Preserved corrupt file as %s", backup_path);
        return ESP_OK;
    }

    ESP_LOGE(TAG, "Could not preserve %s: too many corrupt backups", resolved_path);
    return ESP_ERR_NO_MEM;
}
