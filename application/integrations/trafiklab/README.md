# Trafiklab bus API

This ESP-IDF component fetches the Trafiklab Realtime departure board and decodes it into C structures.

## Configuration

The only configuration file is `config/config.json`, which is ignored by Git and embedded into the firmware at build time.

```json
{
  "api_key": "YOUR_TRAFIKLAB_API_KEY",
  "home_bus_station": "Lahagsgatan",
  "area_id": "740039727",
  "timeout_seconds": 15
}
```

`area_id` is the Trafiklab national stop/area ID. It is not the human-readable stop name. Never add `config/config.json` to Git.

Call `trafiklab_bus_load_config()` to load the embedded values; no filesystem or configuration loader is needed at runtime.

## Include the component

The project root registers `application/integrations/trafiklab/` as an extra ESP-IDF component. Application code can include:

```c
#include "trafiklab_bus.h"
```

## Fetch and decode departures

```c
#include "trafiklab_bus.h"

trafiklab_bus_config_t config;
char *json = NULL;
size_t json_len = 0;
char error[160] = {0};

if (trafiklab_bus_load_config(&config, error, sizeof(error)) != 0) {
    printf("Config failed: %s\n", error);
} else if (trafiklab_bus_get_departures(&config, &json, &json_len,
                                       error, sizeof(error)) != 0) {
    printf("Trafiklab request failed: %s\n", error);
} else {
    trafiklab_bus_departure_list_t departures;

    if (trafiklab_bus_decode_departures(json, json_len, &departures,
                                        error, sizeof(error)) == 0) {
        for (size_t i = 0; i < departures.count; ++i) {
            trafiklab_bus_departure_t *departure = &departures.items[i];
            printf("%s toward %s, scheduled %s, platform %s\n",
                   departure->line,
                   departure->destination,
                   departure->scheduled,
                   departure->platform);
        }
        trafiklab_bus_departure_list_free(&departures);
    } else {
        printf("Trafiklab decode failed: %s\n", error);
    }

    trafiklab_bus_free(json);
}
```

## Public API

- `trafiklab_bus_load_config()` loads the embedded `config/config.json` values into `trafiklab_bus_config_t`.
- `trafiklab_bus_get_departures()` performs the HTTPS GET and returns an owned, NUL-terminated JSON response. The caller releases it with `trafiklab_bus_free()`.
- `trafiklab_bus_decode_departures()` decodes that JSON into `trafiklab_bus_departure_list_t`.
- `trafiklab_bus_departure_list_free()` releases the decoded departure array.
- `trafiklab_bus_free()` releases a raw JSON response.

A successful fetch checks for a 2xx status and limits the response to 1 MiB. HTTPS uses ESP-IDF's certificate bundle.
