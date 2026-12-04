#include "vl53l1x_platform.h"
#include "VL53L1X_ULP_platform.h"

#include <stdbool.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define VL53L1X_MAX_DISPOSITIVOS 8
#define VL53L1X_ESPERA_MS 50

static const char* TAG = "vl53l1x";

typedef struct {
    bool en_uso;
    uint8_t addr7;
    i2c_master_dev_handle_t dev;
} vl53l1x_entrada_t;

static vl53l1x_entrada_t tabla[VL53L1X_MAX_DISPOSITIVOS];

static vl53l1x_entrada_t* buscar_entrada(uint8_t addr7) {
    for (int i = 0; i < VL53L1X_MAX_DISPOSITIVOS; i++) {
        if (tabla[i].en_uso && tabla[i].addr7 == addr7) {
            return &tabla[i];
        }
    }
    return NULL;
}

void vl53l1x_platform_registrar(uint8_t addr7, i2c_master_dev_handle_t dev) {
    vl53l1x_entrada_t *entrada = buscar_entrada(addr7);
    if (entrada == NULL) {
        for (int i = 0; i < VL53L1X_MAX_DISPOSITIVOS; i++) {
            if (!tabla[i].en_uso) {
                entrada = &tabla[i];
                entrada->en_uso = true;
                entrada->addr7 = addr7;
                break;
            }
        }
    }
    if (entrada != NULL) {
        entrada->dev = dev;
    }
}

void vl53l1x_platform_limpiar(void) {
    for (int i = 0; i < VL53L1X_MAX_DISPOSITIVOS; i++) {
        tabla[i].en_uso = false;
        tabla[i].addr7 = 0;
        tabla[i].dev = NULL;
    }
}

static uint8_t leer(uint16_t dev, uint16_t reg, uint8_t *buf, size_t len) {
    vl53l1x_entrada_t *entrada = buscar_entrada((uint8_t)(dev >> 1));
    if (entrada == NULL || entrada->dev == NULL) {
        return 255;
    }
    uint8_t direccion[2] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF)};
    esp_err_t err = i2c_master_transmit(entrada->dev, direccion, sizeof(direccion), VL53L1X_ESPERA_MS);
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "direccion 0x%04X sin ACK en 0x%02X: %s", reg, entrada->addr7, esp_err_to_name(err));
        return 255;
    }
    err = i2c_master_receive(entrada->dev, buf, len, VL53L1X_ESPERA_MS);
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "lectura 0x%04X fallo en 0x%02X: %s", reg, entrada->addr7, esp_err_to_name(err));
        return 255;
    }
    return 0;
}

static uint8_t escribir(uint16_t dev, uint16_t reg, const uint8_t *buf, size_t len) {
    vl53l1x_entrada_t *entrada = buscar_entrada((uint8_t)(dev >> 1));
    if (entrada == NULL || entrada->dev == NULL || len > 4) {
        return 255;
    }
    uint8_t datos[6];
    datos[0] = (uint8_t)(reg >> 8);
    datos[1] = (uint8_t)(reg & 0xFF);
    memcpy(&datos[2], buf, len);
    esp_err_t err = i2c_master_transmit(entrada->dev, datos, len + 2, VL53L1X_ESPERA_MS);
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "escritura 0x%04X fallo en 0x%02X: %s", reg, entrada->addr7, esp_err_to_name(err));
        return 255;
    }
    return 0;
}

uint8_t VL53L1X_ULP_RdByte(uint16_t dev, uint16_t registerAddr, uint8_t *value) {
    return leer(dev, registerAddr, value, 1);
}

uint8_t VL53L1X_ULP_RdWord(uint16_t dev, uint16_t registerAddr, uint16_t *value) {
    uint8_t datos[2];
    uint8_t estado = leer(dev, registerAddr, datos, sizeof(datos));
    if (estado == 0) {
        *value = (uint16_t)((datos[0] << 8) | datos[1]);
    }
    return estado;
}

uint8_t VL53L1X_ULP_RdDWord(uint16_t dev, uint16_t registerAddr, uint32_t *value) {
    uint8_t datos[4];
    uint8_t estado = leer(dev, registerAddr, datos, sizeof(datos));
    if (estado == 0) {
        *value = ((uint32_t)datos[0] << 24) | ((uint32_t)datos[1] << 16) |
                 ((uint32_t)datos[2] << 8) | (uint32_t)datos[3];
    }
    return estado;
}

uint8_t VL53L1X_ULP_WrByte(uint16_t dev, uint16_t registerAddr, uint8_t value) {
    return escribir(dev, registerAddr, &value, 1);
}

uint8_t VL53L1X_ULP_WrWord(uint16_t dev, uint16_t registerAddr, uint16_t value) {
    uint8_t datos[2] = {(uint8_t)(value >> 8), (uint8_t)(value & 0xFF)};
    return escribir(dev, registerAddr, datos, sizeof(datos));
}

uint8_t VL53L1X_ULP_WrDWord(uint16_t dev, uint16_t registerAddr, uint32_t value) {
    uint8_t datos[4] = {
        (uint8_t)(value >> 24),
        (uint8_t)(value >> 16),
        (uint8_t)(value >> 8),
        (uint8_t)(value & 0xFF),
    };
    return escribir(dev, registerAddr, datos, sizeof(datos));
}

void VL53L1X_ULP_WaitMs(uint32_t TimeMs) {
    if (TimeMs == 0) {
        return;
    }
    vTaskDelay(pdMS_TO_TICKS(TimeMs));
}
