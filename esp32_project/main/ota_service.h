#ifndef OTA_SERVICE_H
#define OTA_SERVICE_H

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

esp_err_t ota_service_init(void);
bool ota_service_is_connected(void);

#endif /* OTA_SERVICE_H */
