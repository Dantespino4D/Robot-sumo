#ifndef TELEMETRIA_H
#define TELEMETRIA_H

#include "DatosT.h"
#include "MaquinaEstados.h"
#include "SensorTof.h"
#include "Spi.h"
#include "Wifi.h"
#include "freertos/FreeRTOS.h"

class Telemetria{
	private:
		Datos d;
		portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
		MaquinaEstados* me;
		SensorTof* sr;
		Spi* spi;
		Wifi* wf;
		bool wifiActivo;
		uint32_t seq = 0;

		void recopilar();
	public:
		Telemetria(MaquinaEstados* e, SensorTof* s, Spi* sp, Wifi* w, bool _wifiActivo);
		void actualizar();
		Datos getDatos();
		static uint16_t bateriaMv(uint16_t raw);
};

#endif
