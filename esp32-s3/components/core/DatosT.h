#ifndef DATOS_H
#define DATOS_H

#include <cstdint>

struct Datos{
	int estado;
	int estrategia;
	uint8_t banderas;
	uint16_t ToF[6];
	uint8_t estadoToF[6];
	uint16_t señalToF[6];
	uint16_t ambienteToF[6];
	uint16_t bateria;
	uint16_t bateria_mv;
	int16_t pwm[2];
	uint16_t drv[4];
	uint32_t tiempo;
	uint32_t heap;
	int wifi;
	int ciclo;
	uint8_t Tcrt[4];
	uint32_t seq;
	uint8_t spi_fallos;
};

#endif
