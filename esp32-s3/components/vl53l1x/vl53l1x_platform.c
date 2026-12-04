#include "vl53l1x_platform.h"
#include "VL53L1X_ULP_platform.h"

#include <stdbool.h>
#include <string.h>

#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define VL53L1X_MAX_DISPOSITIVOS 8
#define VL53L1X_ESPERA_MS 50

typedef struct {
    bool en_uso;
    uint8_t addr7;
    i2c_master_dev_handle_t dev;
    StaticSemaphore_t almacen;
    SemaphoreHandle_t completado;
} vl53l1x_entrada_t;

static vl53l1x_entrada_t tabla[VL53L1X_MAX_DISPOSITIVOS];

static bool IRAM_ATTR alTerminar(i2c_master_dev_handle_t dev, const i2c_master_event_data_t *evento, void *arg) {
    vl53l1x_entrada_t *entrada = (vl53l1x_entrada_t*)arg;
    BaseType_t despertar = pdFALSE;
    if (entrada != NULL && entrada->completado != NULL) {
        xSemaphoreGiveFromISR(entrada->completado, &despertar);
    }
    return despertar == pdTRUE;
}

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
                entrada->completado = xSemaphoreCreateBinaryStatic(&entrada->almacen);
                break;
            }
        }
    }
    if (entrada == NULL || entrada->completado == NULL) {
        return;
    }
    entrada->dev = dev;
    i2c_master_event_callbacks_t callback = {
        .on_trans_done = alTerminar,
    };
    i2c_master_register_event_callbacks(dev, &callback, entrada);
}

void vl53l1x_platform_limpiar(void) {
    for (int i = 0; i < VL53L1X_MAX_DISPOSITIVOS; i++) {
        tabla[i].en_uso = false;
        tabla[i].addr7 = 0;
        tabla[i].dev = NULL;
        tabla[i].completado = NULL;
    }
}

static uint8_t esperar(vl53l1x_entrada_t *entrada) {
    if (xSemaphoreTake(entrada->completado, pdMS_TO_TICKS(VL53L1X_ESPERA_MS)) != pdTRUE) {
        return 255;
    }
    return 0;
}

static uint8_t leer(uint16_t dev, uint16_t reg, uint8_t *buf, size_t len) {
    vl53l1x_entrada_t *entrada = buscar_entrada((uint8_t)(dev >> 1));
    if (entrada == NULL || entrada->dev == NULL) {
        return 255;
    }
    uint8_t direccion[2] = {(uint8_t)(reg >> 8), (uint8_t)(reg & 0xFF)};

    xSemaphoreTake(entrada->completado, 0);
    if (i2c_master_transmit(entrada->dev, direccion, sizeof(direccion), 0) != ESP_OK) {
        return 255;
    }
    if (esperar(entrada) != 0) {
        return 255;
    }

    xSemaphoreTake(entrada->completado, 0);
    if (i2c_master_receive(entrada->dev, buf, len, 0) != ESP_OK) {
        return 255;
    }
    return esperar(entrada);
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
    xSemaphoreTake(entrada->completado, 0);
    esp_err_t err = i2c_master_transmit(entrada->dev, datos, len + 2, 0);
    if (err != ESP_OK) {
        return 255;
    }
    return esperar(entrada);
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
