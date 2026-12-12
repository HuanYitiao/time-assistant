#ifndef TA_FILE_SYSTEM_H
#define TA_FILE_SYSTEM_H

#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#define FILE_SYSTEM_MAX_FILE_BYTES 8192

esp_err_t file_system_init(void);
/* Use a relative LittleFS path; the caller must free the allocated contents buffer. */
esp_err_t file_system_read_file(const char *path, uint8_t **contents, size_t *contents_size);
esp_err_t file_system_write_file(const char *path, const void *contents, size_t contents_size);
esp_err_t file_system_preserve_corrupt_file(const char *path);

#endif
