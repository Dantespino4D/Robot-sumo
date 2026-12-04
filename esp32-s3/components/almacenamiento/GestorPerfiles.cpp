#include "GestorPerfiles.h"
#include "Nvs.h"
#include <cctype>
#include <cstdio>
#include <cstring>

static const char* NOMBRE_ESPACIO = "perfiles";

bool GestorPerfiles::nombreValido(const char* nombre){
	if(nombre == nullptr){
		return false;
	}
	size_t largo = strlen(nombre);
	if(largo == 0 || largo > NOMBRE_MAX){
		return false;
	}
	if(nombre[0] == ' ' || nombre[largo - 1] == ' '){
		return false;
	}
	for(size_t i = 0; i < largo; i++){
		unsigned char c = (unsigned char)nombre[i];
		if(c < 0x20 || c > 0x7E){
			return false;
		}
	}
	return true;
}

bool GestorPerfiles::mismoNombre(const char* a, const char* b){
	if(a == nullptr || b == nullptr){
		return false;
	}
	while(*a != '\0' && *b != '\0'){
		if(tolower((unsigned char)*a) != tolower((unsigned char)*b)){
			return false;
		}
		a++;
		b++;
	}
	return *a == '\0' && *b == '\0';
}

void GestorPerfiles::claveDe(int slot, char* clave, size_t max){
	snprintf(clave, max, "p%d", slot);
}

int GestorPerfiles::buscar(const char* nombre) const {
	for(int i = 0; i < MAX; i++){
		if(indice.nombres[i][0] != '\0' && mismoNombre(indice.nombres[i], nombre)){
			return i;
		}
	}
	return -1;
}

int GestorPerfiles::libre() const {
	for(int i = 0; i < MAX; i++){
		if(indice.nombres[i][0] == '\0'){
			return i;
		}
	}
	return -1;
}

bool GestorPerfiles::cargarIndice(){
	Nvs nvs(NOMBRE_ESPACIO);
	size_t largo = sizeof(Indice);
	if(!nvs.leerBlob("indice", &indice, &largo)){
		return false;
	}
	if(largo != sizeof(Indice) || indice.magic != MAGIC_INDICE || indice.version != VERSION || indice.cantidad > MAX){
		return false;
	}
	int contador = 0;
	for(int i = 0; i < MAX; i++){
		if(indice.nombres[i][0] == '\0'){
			continue;
		}
		if(memchr(indice.nombres[i], '\0', NOMBRE_MAX + 1) == nullptr || !nombreValido(indice.nombres[i])){
			return false;
		}
		for(int j = 0; j < i; j++){
			if(indice.nombres[j][0] != '\0' && mismoNombre(indice.nombres[i], indice.nombres[j])){
				return false;
			}
		}
		contador++;
	}
	return contador == indice.cantidad;
}

bool GestorPerfiles::guardarIndice(){
	Nvs nvs(NOMBRE_ESPACIO);
	if(!nvs.guardarBlob("indice", &indice, sizeof(Indice))){
		return false;
	}
	Indice verificado{};
	size_t largo = sizeof(Indice);
	if(!nvs.leerBlob("indice", &verificado, &largo)){
		return false;
	}
	return largo == sizeof(Indice) && memcmp(&indice, &verificado, sizeof(Indice)) == 0;
}

bool GestorPerfiles::begin(){
	if(cargarIndice()){
		return true;
	}

	memset(&indice, 0, sizeof(indice));
	indice.magic = MAGIC_INDICE;
	indice.version = VERSION;
	indice.cantidad = 0;

	Nvs nvs(NOMBRE_ESPACIO);
	for(int i = 0; i < MAX; i++){
		char clave[8];
		claveDe(i, clave, sizeof(clave));
		size_t largo = sizeof(blob);
		if(!nvs.leerBlob(clave, blob, &largo)){
			continue;
		}
		if(largo < sizeof(Cabecera)){
			continue;
		}
		Cabecera cabecera{};
		memcpy(&cabecera, blob, sizeof(cabecera));
		if(cabecera.magic != MAGIC_PERFIL || cabecera.version != VERSION || cabecera.largo > JSON_MAX){
			continue;
		}
		if(sizeof(Cabecera) + cabecera.largo > largo || !nombreValido(cabecera.nombre)){
			continue;
		}
		bool duplicado = false;
		for(int j = 0; j < i; j++){
			if(indice.nombres[j][0] != '\0' && mismoNombre(indice.nombres[j], cabecera.nombre)){
				duplicado = true;
				break;
			}
		}
		if(duplicado){
			continue;
		}
		memcpy(indice.nombres[i], cabecera.nombre, NOMBRE_MAX + 1);
		indice.nombres[i][NOMBRE_MAX] = '\0';
		indice.cantidad++;
	}
	return guardarIndice();
}

int GestorPerfiles::listar(char nombres[][NOMBRE_MAX + 1], int max) const {
	if(nombres == nullptr || max <= 0){
		return 0;
	}
	int contador = 0;
	for(int i = 0; i < MAX && contador < max; i++){
		if(indice.nombres[i][0] != '\0'){
			memcpy(nombres[contador], indice.nombres[i], NOMBRE_MAX + 1);
			contador++;
		}
	}
	return contador;
}

ResultadoPerfil GestorPerfiles::guardar(const char* nombre, const char* json){
	if(!nombreValido(nombre) || json == nullptr){
		return ResultadoPerfil::NOMBRE_INVALIDO;
	}
	size_t largoJson = strlen(json);
	if(largoJson == 0 || largoJson > JSON_MAX){
		return ResultadoPerfil::JSON_GRANDE;
	}
	if(buscar(nombre) >= 0){
		return ResultadoPerfil::EXISTE;
	}
	int slot = libre();
	if(slot < 0){
		return ResultadoPerfil::LLENOS;
	}

	Cabecera cabecera{};
	cabecera.magic = MAGIC_PERFIL;
	cabecera.version = VERSION;
	cabecera.largo = (uint16_t)largoJson;
	snprintf(cabecera.nombre, NOMBRE_MAX + 1, "%s", nombre);

	memcpy(blob, &cabecera, sizeof(cabecera));
	memcpy(blob + sizeof(cabecera), json, largoJson);
	size_t largoBlob = sizeof(cabecera) + largoJson;

	char clave[8];
	claveDe(slot, clave, sizeof(clave));
	Nvs nvs(NOMBRE_ESPACIO);
	if(!nvs.guardarBlob(clave, blob, largoBlob)){
		return ResultadoPerfil::NVS_ERROR;
	}

	uint8_t verificado[BLOB_MAX] = {0};
	size_t largoVerificado = sizeof(verificado);
	if(!nvs.leerBlob(clave, verificado, &largoVerificado) || largoVerificado != largoBlob || memcmp(blob, verificado, largoBlob) != 0){
		nvs.borrarClave(clave);
		return ResultadoPerfil::NVS_ERROR;
	}

	snprintf(indice.nombres[slot], NOMBRE_MAX + 1, "%s", nombre);
	indice.cantidad++;
	if(!guardarIndice()){
		indice.nombres[slot][0] = '\0';
		indice.cantidad--;
		nvs.borrarClave(clave);
		return ResultadoPerfil::NVS_ERROR;
	}
	return ResultadoPerfil::OK;
}

ResultadoPerfil GestorPerfiles::cargar(const char* nombre, char* json, size_t max){
	int slot = buscar(nombre);
	if(slot < 0){
		return ResultadoPerfil::NO_EXISTE;
	}
	char clave[8];
	claveDe(slot, clave, sizeof(clave));
	Nvs nvs(NOMBRE_ESPACIO);
	size_t largo = sizeof(blob);
	if(!nvs.leerBlob(clave, blob, &largo)){
		return ResultadoPerfil::NVS_ERROR;
	}
	if(largo < sizeof(Cabecera)){
		return ResultadoPerfil::NVS_ERROR;
	}
	Cabecera cabecera{};
	memcpy(&cabecera, blob, sizeof(cabecera));
	if(cabecera.magic != MAGIC_PERFIL || cabecera.version != VERSION || cabecera.largo > JSON_MAX){
		return ResultadoPerfil::NVS_ERROR;
	}
	if(sizeof(Cabecera) + cabecera.largo > largo || !mismoNombre(cabecera.nombre, nombre)){
		return ResultadoPerfil::NVS_ERROR;
	}
	if(json == nullptr || max <= cabecera.largo){
		return ResultadoPerfil::JSON_GRANDE;
	}
	memcpy(json, blob + sizeof(cabecera), cabecera.largo);
	json[cabecera.largo] = '\0';
	return ResultadoPerfil::OK;
}

ResultadoPerfil GestorPerfiles::borrar(const char* nombre){
	int slot = buscar(nombre);
	if(slot < 0){
		return ResultadoPerfil::NO_EXISTE;
	}
	char respaldo[NOMBRE_MAX + 1];
	memcpy(respaldo, indice.nombres[slot], NOMBRE_MAX + 1);
	indice.nombres[slot][0] = '\0';
	indice.cantidad--;
	if(!guardarIndice()){
		memcpy(indice.nombres[slot], respaldo, NOMBRE_MAX + 1);
		indice.cantidad++;
		return ResultadoPerfil::NVS_ERROR;
	}
	char clave[8];
	claveDe(slot, clave, sizeof(clave));
	Nvs nvs(NOMBRE_ESPACIO);
	nvs.borrarClave(clave);
	return ResultadoPerfil::OK;
}

bool GestorPerfiles::existe(const char* nombre) const {
	return buscar(nombre) >= 0;
}
