#ifndef GESTORPERFILES_H
#define GESTORPERFILES_H

#include <cstddef>
#include <cstdint>

enum class ResultadoPerfil : uint8_t {
	OK,
	NOMBRE_INVALIDO,
	EXISTE,
	LLENOS,
	NO_EXISTE,
	NVS_ERROR,
	JSON_GRANDE,
};

class GestorPerfiles{
	public:
		static constexpr int MAX = 8;
		static constexpr int NOMBRE_MAX = 24;
		static constexpr int JSON_MAX = 2048;

		bool begin();
		int capacidad() const { return MAX; }
		int usados() const { return indice.cantidad; }
		int listar(char nombres[][NOMBRE_MAX + 1], int max) const;
		ResultadoPerfil guardar(const char* nombre, const char* json);
		ResultadoPerfil cargar(const char* nombre, char* json, size_t max);
		ResultadoPerfil borrar(const char* nombre);
		bool existe(const char* nombre) const;

	private:
		#pragma pack(push, 1)
		struct Cabecera {
			uint32_t magic;
			uint16_t version;
			uint16_t largo;
			char nombre[NOMBRE_MAX + 1];
		};
		struct Indice {
			uint32_t magic;
			uint16_t version;
			uint16_t cantidad;
			char nombres[MAX][NOMBRE_MAX + 1];
		};
		#pragma pack(pop)

		static constexpr uint32_t MAGIC_INDICE = 0x314E4449u;
		static constexpr uint32_t MAGIC_PERFIL = 0x31465250u;
		static constexpr uint16_t VERSION = 1;
		static constexpr int BLOB_MAX = sizeof(Cabecera) + JSON_MAX;

		Indice indice{};
		uint8_t blob[BLOB_MAX] = {0};

		bool cargarIndice();
		bool guardarIndice();
		int buscar(const char* nombre) const;
		int libre() const;
		static bool nombreValido(const char* nombre);
		static bool mismoNombre(const char* a, const char* b);
		static void claveDe(int slot, char* clave, size_t max);
};

#endif
