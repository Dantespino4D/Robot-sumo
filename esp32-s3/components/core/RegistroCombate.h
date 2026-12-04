#ifndef REGISTROCOMBATE_H
#define REGISTROCOMBATE_H

#include <cstdint>
#include "DatosT.h"

class RegistroCombate{
	private:
		Datos* buffer;
		uint32_t capacidad;
		uint32_t escritos;
		bool activo;
		bool overflow;
		bool finalizado;
		uint8_t resultado;
		uint32_t seq_anterior;

	public:
		RegistroCombate();
		~RegistroCombate();

		bool reservar();
		bool iniciar();
		void muestrear(const Datos& d);
		void finalizar(uint8_t resultado = 0);
		void reset();

		bool getActivo() const;
		bool getOverflow() const;
		bool getFinalizado() const;
		uint8_t getResultado() const;
		uint32_t getEscritos() const;
		uint32_t getCapacidad() const;
		const Datos* getBuffer() const;
};

#endif
