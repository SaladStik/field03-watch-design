#pragma once
// Simulated ESP-IDF SNTP status (see sim_hw.cpp): "completed" once the fake time server has
// answered after configTzTime(), and reading "completed" resets it, as on the ESP32.
typedef enum { SNTP_SYNC_MODE_IMMED, SNTP_SYNC_MODE_SMOOTH } sntp_sync_mode_t;
typedef enum { SNTP_SYNC_STATUS_RESET, SNTP_SYNC_STATUS_COMPLETED, SNTP_SYNC_STATUS_IN_PROGRESS } sntp_sync_status_t;
void sntp_set_sync_mode(sntp_sync_mode_t mode);
sntp_sync_status_t sntp_get_sync_status(void);
void sntp_set_sync_status(sntp_sync_status_t status);
