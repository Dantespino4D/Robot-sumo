#include "SensorTof.h"
#include "driver/i2c_types.h"
#include <climits>
#include "Nvs.h"
#include "rgb.h"
#include "eventos.h"
#include "pines.h"
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/projdefs.h"
#include "freertos/task.h"
#include "driver/i2c_master.h"
#include "esp_heap_caps.h"
#include "portmacro.h"
#include <cstddef>
#include "esp_task_wdt.h"
#include "vl53l1x_platform.h"
#include "isr_gpio.h"

extern "C" {
#include "VL53L1X_ULP_api.h"
}

static const char* TAG = "SensorToF";

SensorTof* SensorTof::instancia = nullptr;

SensorTof::SensorTof(GestorI2C& _i2c, const uint8_t* _dir, int _maxd):
	i2c(_i2c),
	xshut{XSHUT_1, XSHUT_2, XSHUT_3, XSHUT_4, XSHUT_5, XSHUT_6},
	intp{INT_1, INT_2, INT_3, INT_4, INT_5, INT_6},
	listo{0},
	maxd(_maxd)
{
	tx = (uint8_t*)heap_caps_malloc(32, MALLOC_CAP_DMA | MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
	rx = (uint8_t*)heap_caps_malloc(32, MALLOC_CAP_DMA | MALLOC_CAP_8BIT | MALLOC_CAP_INTERNAL);
	for(int i = 0; i < NUM_TOF; i++){
		dir[i] = _dir[i];
		presente[i] = false;
		listo[i] = 0;
		data[i].distancia = 8190;
		data[i].estado = 0;
		data[i].señal = 0;
		data[i].ambiente = 0;
	}
}

bool SensorTof::configurar(uint8_t i, bool arrancar){
	i2c_master_dev_handle_t dev29 = i2c.get_device(0x29);
	if(dev29 == nullptr){
		ESP_LOGE(TAG, "Sin manejador I2C para ToF #%u", i);
		presente[i] = false;
		return false;
	}
	vl53l1x_platform_registrar(0x29, dev29);

	uint16_t id = 0;
	uint8_t estado = VL53L1X_ULP_GetSensorId(0x52, &id);
	if(estado != 0 || id != 0xEACC){
		ESP_LOGE(TAG, "ToF #%u ausente o modelo 0x%04X (estado 0x%02X)", i, id, estado);
		gpio_set_level(xshut[i], 0);
		presente[i] = false;
		return false;
	}

	estado = VL53L1X_ULP_SensorInit(0x52);
	if(estado != 0){
		ESP_LOGE(TAG, "Fallo init ToF #%u (0x%02X)", i, estado);
		gpio_set_level(xshut[i], 0);
		presente[i] = false;
		return false;
	}

	if(VL53L1X_ULP_SetI2CAddress(0x52, (uint8_t)(dir[i] << 1)) != 0){
		ESP_LOGE(TAG, "Fallo remapeo ToF #%u", i);
		gpio_set_level(xshut[i], 0);
		presente[i] = false;
		return false;
	}

	i2c_master_dev_handle_t dev = i2c.get_device(dir[i]);
	if(dev == nullptr){
		ESP_LOGE(TAG, "Sin manejador I2C para ToF #%u en 0x%02X", i, dir[i]);
		gpio_set_level(xshut[i], 0);
		presente[i] = false;
		return false;
	}
	vl53l1x_platform_registrar(dir[i], dev);

	uint16_t dev8 = (uint16_t)dir[i] << 1;
	uint8_t config = 0;
	config |= VL53L1X_ULP_SetInterMeasurementInMs(dev8, 33);
	config |= VL53L1X_ULP_WrByte(dev8, 0x007F, 231);
	config |= VL53L1X_ULP_WrByte(dev8, 0x0080, 0x3F);
	config |= VL53L1X_ULP_SetInterruptConfiguration(dev8, 0, 0);
	if(config != 0){
		ESP_LOGE(TAG, "Fallo configuracion ToF #%u (0x%02X)", i, config);
		gpio_set_level(xshut[i], 0);
		presente[i] = false;
		return false;
	}

	presente[i] = true;
	if(arrancar){
		if(VL53L1X_ULP_StartRanging(dev8) != 0){
			ESP_LOGE(TAG, "Error iniciando ranging en ToF #%u", i);
			gpio_set_level(xshut[i], 0);
			presente[i] = false;
			return false;
		}
	}

	if(arrancar){
		ESP_LOGI(TAG, "ToF #%u listo en 0x%02X", i, dir[i]);
	}
	return true;
}

bool SensorTof::begin(){
	nvsLeer();
	bool todos = true;
	instancia = this;

	//configuracion de los pines xshut
	gpio_config_t io_conf = {};
	io_conf.intr_type = GPIO_INTR_DISABLE;
	io_conf.mode = GPIO_MODE_INPUT_OUTPUT;
	io_conf.pin_bit_mask = 0;
	for(int i = 0; i < NUM_TOF; i++){
		io_conf.pin_bit_mask |= (1ULL << xshut[i]);
	}
	gpio_config(&io_conf);

	//configuracion de los pines de interrupcion
	gpio_config_t io_conf_intp = {};
	io_conf_intp.intr_type = GPIO_INTR_NEGEDGE;
	io_conf_intp.mode = GPIO_MODE_INPUT;
	io_conf_intp.pin_bit_mask = 0;
	for(int i = 0; i < NUM_TOF; i++){
		io_conf_intp.pin_bit_mask |= (1ULL << intp[i]);
	}
	gpio_config(&io_conf_intp);

	//instalar las interrupciones si no estan instaladas
	esp_err_t isr_err = instalarServicioIsrGpio();
	if (isr_err != ESP_OK) {
		ESP_LOGE(TAG, "Error instalando ISR service ToF: %s", esp_err_to_name(isr_err));
	}

	//añadir las interrupciones
	for(int i = 0; i < NUM_TOF; i++){
		gpio_isr_handler_add(intp[i], &SensorTof::tofIntr, (void*)i);
	}

	//apagado general de los xshut
	for(int i = 0; i < NUM_TOF; i++){
		gpio_set_level(xshut[i], 0);
	}
	vTaskDelay(pdMS_TO_TICKS(10));

	i2c_master_dev_handle_t devPrueba = i2c.get_device(0x29);
	if(devPrueba != nullptr){
		vl53l1x_platform_registrar(0x29, devPrueba);
		for(int i = 0; i < NUM_TOF; i++){
			gpio_set_level(xshut[i], 1);
		}
		vTaskDelay(pdMS_TO_TICKS(50));
		uint16_t idPrueba = 0;
		uint8_t estadoPrueba = VL53L1X_ULP_GetSensorId(0x52, &idPrueba);
		ESP_LOGI(TAG, "Prueba XSHUT todos altos: id 0x%04X estado 0x%02X", idPrueba, estadoPrueba);
		ESP_LOGI(TAG, "Niveles I2C SDA %d SCL %d", gpio_get_level(SDA), gpio_get_level(SCL));
		for(uint8_t a = 0x08; a < 0x78; a++){
			if(i2c_master_probe(i2c.get_bus(), a, 20) == ESP_OK){
				ESP_LOGI(TAG, "I2C responde en 0x%02X", a);
			}
		}
		for(int i = 0; i < NUM_TOF; i++){
			gpio_set_level(xshut[i], 0);
		}
		vTaskDelay(pdMS_TO_TICKS(10));
	}

	//creacion de la tarea
	tarea = xTaskCreateStaticPinnedToCore(SensorTof::tareaTof, "tareaTof", sizeof(stackTof), this, 10, stackTof, &tcbTof, 0);

	for(int i = 0; i < NUM_TOF; i++){
		gpio_set_level(xshut[i], 1);
		vTaskDelay(pdMS_TO_TICKS(20));
		ESP_LOGI(TAG, "XSHUT #%d GPIO%d nivel %d", i, (int)xshut[i], gpio_get_level(xshut[i]));
		if(!configurar(i, true)){
			todos = false;
		}
	}

	int activos = 0;
	for(int i = 0; i < NUM_TOF; i++){
		if(presente[i]){
			activos++;
		}
	}
	ESP_LOGI(TAG, "ToF operativos: %d/%d", activos, NUM_TOF);
	return todos;
}

void SensorTof::reasignar(){
	for(int i = 0; i < NUM_TOF; i++){
		gpio_set_level(xshut[i], 0);
	}
	vTaskDelay(pdMS_TO_TICKS(10));
	vl53l1x_platform_limpiar();
	for(int i = 0; i < NUM_TOF; i++){
		gpio_set_level(xshut[i], 1);
		vTaskDelay(pdMS_TO_TICKS(10));
		configurar(i, true);
		esp_task_wdt_reset();
	}
	ESP_LOGI(TAG, "Reasignacion de direcciones ToF completada");
}

SensorTof::TofData SensorTof::dist(uint8_t i2c_dir){
	//preparamos los buffers
	tx[0] = 0x00;
	tx[1] = 0x89;

    i2c_master_dev_handle_t dev = i2c.get_device(i2c_dir);

	//iniciamos lectua
	esp_err_t fallo = dev ? i2c_master_transmit_receive(dev, tx, 2, rx, 15, 50) : ESP_FAIL;

    //guardamos los datos en el struct
	TofData res;
	res.distancia = (rx[13] << 8) | rx[14];
	res.estado = rx[0] & 0x1F;
	res.señal = (rx[5] << 8) | rx[6];
	res.ambiente = (rx[7] << 8) | rx[8];

	//limpiamos el registro de interrupcion
	tx[0] = 0x00;
	tx[1] = 0x86;
	tx[2] = 0x01;
	esp_err_t limpiar = dev ? i2c_master_transmit(dev, tx, 3, 50) : ESP_FAIL;

	//evaluaos errores
	if(fallo != ESP_OK || limpiar != ESP_OK){
		//manejamos el error
		i2c.error();
		res.distancia = 8190;
		res.estado = 255;
	}else{
		i2c.reset();
	}
	//retornamos el resultado
	return res;
}

void IRAM_ATTR SensorTof::tofIntr(void* arg){
	//recibe el puntero del sensor que genero la interrupcion
	uint8_t tof =(uint8_t) (uint32_t) arg;
	BaseType_t cambioC = pdFALSE;

	if (instancia == nullptr || instancia->tarea == NULL) {
		return;
	}

	if (!instancia->presente[tof]) {
		return;
	}

	//se marca cual fue el sensor que dio la interrupcion
	instancia->listo[tof] = true;

	vTaskNotifyGiveFromISR(instancia->tarea, &cambioC);

	//cambia el estado del bit correspondiente al sensor que genero la interrupcion
	if(cambioC){
		portYIELD_FROM_ISR();
	}
}

void SensorTof::tareaTof(void* pvParameters){
	//suscribir la tarea al watchdog
	esp_err_t err = esp_task_wdt_add(NULL);
	if(err != ESP_OK){
		ESP_LOGE(TAG, "Error al suscribir al watchdog: %s", esp_err_to_name(err));
	}


	SensorTof* sensor = (SensorTof*)pvParameters;
	while(true){
		esp_task_wdt_reset();
		ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(10));
		//verificamos que el i2c este funcionando
		if(!sensor->i2c.verify()){
			vTaskDelay(pdMS_TO_TICKS(5));
			if(sensor->dist(sensor->dir[0]).estado == 255){
				ESP_LOGE(TAG, "direcciones perdida");
				sensor->reasignar();
			}
			continue;
		}
		//procesamos los sensores que tengan un dato listo
		for(int i = 0; i < NUM_TOF; i++){
			//verificamos si el sensor tiene un dato listo
			if(sensor->listo[i]){
				//se recolectan los datos
				sensor->listo[i] = 0;
				TofData res = sensor->dist(sensor->dir[i]);
				bool valido = res.estado == 0 && res.distancia < sensor->maxd;

				portENTER_CRITICAL(&sensor->mux);
				sensor->data[i] = res;
				if(!valido){
					sensor->data[i].distancia = 8190;
				}
				portEXIT_CRITICAL(&sensor->mux);

				//validaciones y eventos
				if(valido){
					//evento de deteccion
					xEventGroupSetBits(eventos, TOF_BITS[i]);
				}else{
					//evento de no deteccion
					xEventGroupClearBits(eventos, TOF_BITS[i]);
				}
			}
		}
	}
	vTaskDelete(NULL);
}

void SensorTof::nvsLeer(){
	Nvs nvs("sensores");
	maxd = nvs.leer("dist_max", maxd);
	maxd = maxd * 10;
}

void SensorTof::getDatos(TofData out[NUM_TOF]){
	portENTER_CRITICAL(&mux);
	for(int i=0; i<NUM_TOF; i++){
		out[i] = data[i];
	}
	portEXIT_CRITICAL(&mux);
}
