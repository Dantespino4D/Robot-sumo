#include "RegistroCombate.h"
#include "esp_heap_caps.h"

#define REGISTRO_BYTES (2u * 1024u * 1024u)

RegistroCombate::RegistroCombate():
	buffer(nullptr),
	capacidad(0),
	escritos(0),
	activo(false),
	overflow(false),
	finalizado(false),
	resultado(0),
	seq_anterior(0)
{}

RegistroCombate::~RegistroCombate(){
	if(buffer != nullptr){
		heap_caps_free(buffer);
		buffer = nullptr;
	}
}

bool RegistroCombate::reservar(){
	if(buffer != nullptr){
		return true;
	}
	buffer = (Datos*)heap_caps_malloc(REGISTRO_BYTES, MALLOC_CAP_SPIRAM);
	if(buffer == nullptr){
		return false;
	}
	capacidad = REGISTRO_BYTES / sizeof(Datos);
	return true;
}

bool RegistroCombate::iniciar(){
	if(!reservar()){
		return false;
	}
	escritos = 0;
	overflow = false;
	finalizado = false;
	resultado = 0;
	seq_anterior = 0;
	activo = true;
	return true;
}

void RegistroCombate::muestrear(const Datos& d){
	if(!activo || overflow){
		return;
	}
	if(escritos >= capacidad){
		overflow = true;
		activo = false;
		finalizado = true;
		resultado = 0;
		return;
	}
	if(d.seq == seq_anterior){
		return;
	}
	seq_anterior = d.seq;
	buffer[escritos] = d;
	escritos++;
}

void RegistroCombate::finalizar(uint8_t resultado){
	activo = false;
	finalizado = true;
	this->resultado = resultado;
}

void RegistroCombate::reset(){
	escritos = 0;
	overflow = false;
	finalizado = false;
	resultado = 0;
	seq_anterior = 0;
}

bool RegistroCombate::getActivo() const{
	return activo;
}

bool RegistroCombate::getOverflow() const{
	return overflow;
}

bool RegistroCombate::getFinalizado() const{
	return finalizado;
}

uint8_t RegistroCombate::getResultado() const{
	return resultado;
}

uint32_t RegistroCombate::getEscritos() const{
	return escritos;
}

uint32_t RegistroCombate::getCapacidad() const{
	return capacidad;
}

const Datos* RegistroCombate::getBuffer() const{
	return buffer;
}
