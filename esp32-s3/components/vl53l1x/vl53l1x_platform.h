#pragma once

#include <stdint.h>
#include "driver/i2c_master.h"

#ifdef __cplusplus
extern "C" {
#endif

void vl53l1x_platform_registrar(uint8_t addr7, i2c_master_dev_handle_t dev);
void vl53l1x_platform_limpiar(void);

#ifdef __cplusplus
}
#endif
