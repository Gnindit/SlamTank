#pragma once
#include <cstdint>
#define CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE 1
#define ESP_OK 0
enum { ESP_PARTITION_TYPE_APP, ESP_PARTITION_TYPE_DATA };
enum { ESP_PARTITION_SUBTYPE_APP_OTA_0, ESP_PARTITION_SUBTYPE_APP_OTA_1, ESP_PARTITION_SUBTYPE_DATA_NVS, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, ESP_PARTITION_SUBTYPE_DATA_OTA };
struct esp_partition_t { uint32_t address, size; };
static esp_partition_t partitions[] = {{0x10000,0x300000}, {0x310000,0x300000}, {0x9000,0x5000}, {0x610000,0x9f0000}, {0xe000,0x2000}};
inline const esp_partition_t* esp_partition_find_first(int, int subtype, const char*) { return &partitions[subtype]; }
inline const esp_partition_t* esp_ota_get_running_partition() { return partitions; }
enum esp_ota_img_states_t { ESP_OTA_IMG_VALID, ESP_OTA_IMG_PENDING_VERIFY };
static esp_ota_img_states_t imageState = ESP_OTA_IMG_VALID;
static unsigned confirmations = 0;
inline int esp_ota_get_state_partition(const esp_partition_t*, esp_ota_img_states_t* state) { *state = imageState; return ESP_OK; }
inline int esp_ota_mark_app_valid_cancel_rollback() { imageState = ESP_OTA_IMG_VALID; ++confirmations; return ESP_OK; }
