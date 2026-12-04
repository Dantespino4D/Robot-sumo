#ifndef ALMACENAMIENTO_H
#define ALMACENAMIENTO_H

#include <cstdint>
#include <cstdio>
#include "DatosT.h"

struct CabeceraCombate{
	uint32_t magic;
	uint16_t version;
	uint16_t freq_hz;
	uint32_t num_muestras;
	uint32_t tam_muestra;
	uint32_t uptime0_ms;
	uint8_t resultado;
	uint8_t relleno[3];
	uint32_t crc;
};

struct CombateInfo{
	char nombre[32];
	uint32_t bytes;
	uint32_t muestras;
	uint32_t uptime0_ms;
	uint8_t resultado;
};

struct CombateArchivo{
	FILE* archivo;
	CabeceraCombate cabecera;
	uint32_t bytes;
};

class Almacenamiento{
	private:
		void limpiarTemporales();
	public:
		bool montar();
		bool guardarCombate(const Datos* buf, uint32_t n, uint32_t uptime0, uint8_t resultado);
		int listarCombates();
		int listar(CombateInfo* info, int max);
		bool borrarCombate(const char* nombre);
		bool abrirCombate(const char* nombre, CombateArchivo* archivo);
		size_t leerCombate(CombateArchivo* archivo, void* datos, size_t largo);
		void cerrarCombate(CombateArchivo* archivo);
		static bool nombreValido(const char* nombre);
		uint32_t espacioLibre();
		uint32_t espacioTotal();
		bool borrarTodo();
};

#endif
