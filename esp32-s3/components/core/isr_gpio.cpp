#include "isr_gpio.h"
#include "driver/gpio.h"

esp_err_t instalarServicioIsrGpio(void) {
	static bool instalado = false;
	if (instalado) {
		return ESP_OK;
	}
	esp_err_t err = gpio_install_isr_service(ESP_INTR_FLAG_IRAM);
	if (err == ESP_OK || err == ESP_ERR_INVALID_STATE) {
		instalado = true;
		return ESP_OK;
	}
	return err;
}
