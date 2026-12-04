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
		uint32_t seq_anterior;

	public:
		RegistroCombate();
		~RegistroCombate();

		bool reservar();
		bool iniciar();
		void muestrear(const Datos& d);
		void finalizar();
		void reset();

		bool getActivo() const;
		bool getOverflow() const;
		uint32_t getEscritos() const;
		uint32_t getCapacidad() const;
		const Datos* getBuffer() const;
};

#endif
