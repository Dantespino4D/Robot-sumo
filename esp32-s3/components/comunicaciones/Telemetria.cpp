#include "Telemetria.h"
#include "esp_system.h"
#include <cstdint>

#define BANDERA_INICIO (1u << 0)
#define BANDERA_EVASION (1u << 1)
#define BANDERA_STOP (1u << 2)

Telemetria::Telemetria(MaquinaEstados* e, SensorTof* s, Spi* sp, Wifi* w, bool _wifiActivo):
	d{},
	me(e),
	sr(s),
	spi(sp),
	wf(w),
	wifiActivo(_wifiActivo)
{}

uint16_t Telemetria::bateriaMv(uint16_t raw){
	return (uint16_t)(((uint32_t)raw * 3300u * 32u) / (4095u * 10u));
}

void Telemetria::recopilar(){
	Datos n{};

	n.estado = me->getEstado();
	n.estrategia = me->getEstrategia();
	n.banderas = 0;
	if(me->getInicio()){
		n.banderas |= BANDERA_INICIO;
	}
	if(me->getEvasion()){
		n.banderas |= BANDERA_EVASION;
	}
	if(me->getEstop()){
		n.banderas |= BANDERA_STOP;
	}
	n.ciclo = me->getCicloUs();

	n.pwm[0] = spi->getObj_1();
	n.pwm[1] = spi->getObj_2();
	n.spi_fallos = spi->getFallos();

	Stm_t stm = spi->getTelemetria();
	n.drv[0] = stm.drv_1;
	n.drv[1] = stm.drv_2;
	n.drv[2] = stm.drv_3;
	n.drv[3] = stm.drv_4;
	n.bateria = stm.bateria;
	n.bateria_mv = bateriaMv(stm.bateria);
	n.Tcrt[0] = stm.tcrt_1;
	n.Tcrt[1] = stm.tcrt_2;
	n.Tcrt[2] = stm.tcrt_3;
	n.Tcrt[3] = stm.tcrt_4;

	if(sr != nullptr){
		SensorTof::TofData tof[NUM_TOF];
		sr->getDatos(tof);
		for(int i = 0; i < NUM_TOF; i++){
			n.ToF[i] = tof[i].distancia;
			n.estadoToF[i] = (uint8_t)tof[i].estado;
			n.señalToF[i] = tof[i].señal;
			n.ambienteToF[i] = tof[i].ambiente;
		}
	}

	if(wifiActivo && wf != nullptr){
		wf->signalW(&n.wifi);
	}else{
		n.wifi = 0;
	}
	n.tiempo = xTaskGetTickCount() * portTICK_PERIOD_MS;
	n.heap = (uint32_t)esp_get_free_heap_size();
	n.seq = ++seq;

	portENTER_CRITICAL(&mux);
	d = n;
	portEXIT_CRITICAL(&mux);
}

void Telemetria::actualizar(){
	recopilar();
}

Datos Telemetria::getDatos(){
	portENTER_CRITICAL(&mux);
	Datos copia = d;
	portEXIT_CRITICAL(&mux);
	return copia;
}
