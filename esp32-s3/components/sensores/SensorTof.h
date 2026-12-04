#ifndef SENSORTOF_H
#define SENSORTOF_H

#include "sdkconfig.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "GestorI2C.h"
#include "driver/gpio.h"
#include "esp_attr.h"

//numero de sensores ToF
#define NUM_TOF 6

class SensorTof{
	public:
		//struct de los datos leidos
		struct TofData {
			uint16_t distancia;
			uint16_t estado;
			uint16_t señal;
			uint16_t ambiente;
		};

	private:
		//gestor I2C
		GestorI2C& i2c;
		//el controlador de la tarea
		TaskHandle_t tarea = NULL;
		//tcb de la tarea
		StaticTask_t tcbTof;
		//stack de la tarea
		StackType_t stackTof[4096];
		//instancia de la clase para la interrupcion
		static SensorTof* instancia;
		//pines xshut
		gpio_num_t xshut[NUM_TOF];
		//pines de interrupcion
		gpio_num_t intp[NUM_TOF];
		//direcciones I2C
		uint8_t dir[NUM_TOF];
		volatile bool presente[NUM_TOF];
		//arreglo donde se marca cual sensor tiene un dato listo
		volatile uint8_t listo[NUM_TOF];
		//distancia maxima
		int maxd;
		//variables de las lecturas de los sensores
		TofData data[NUM_TOF];
		portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
		//buffer de lectura del DMA
		uint8_t* rx;
		//buffer de escritura del DMA
		uint8_t* tx;
		bool configurar(uint8_t i, bool arrancar);
		void reasignar();
		//metodo que lee si hay una distancia maxima en nvs
		void nvsLeer();

	public:
		//constructor
		SensorTof(GestorI2C& _i2c, const uint8_t* _dir, int _maxd);
		//inicializa los sensores ToF
		bool begin();
		//leera los valores de los sensores
		TofData dist(uint8_t i2c_dir);
		//atiende las interrupciones
		static void IRAM_ATTR tofIntr(void* arg);
		//tarea que procesara los datos
		static void tareaTof(void* pvParameters);
		//callback del DMA
		static bool IRAM_ATTR dmaCallback(i2c_master_dev_handle_t dev, const i2c_master_event_data_t* event, void* arg);
		void getDatos(TofData out[NUM_TOF]);
};

#endif // SENSORTOF_H
