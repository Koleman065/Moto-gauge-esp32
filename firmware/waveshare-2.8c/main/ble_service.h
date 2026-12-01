#pragma once
#include "esp_err.h"

/* Start NimBLE, register the gauge GATT service and begin advertising as "MotoGauge". */
esp_err_t ble_service_start(void);

/* Send a transport command to the phone (notify). Returns ESP_ERR_INVALID_STATE if
 * no phone is connected or it hasn't subscribed to the cmd characteristic. */
esp_err_t ble_service_send_cmd(const char *cmd);

/* Forget every bonded phone (and drop the current connection) so a new phone can pair. */
void ble_service_clear_bonds(void);
