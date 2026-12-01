#pragma once
#include <opencv2/opencv.hpp>

// Extraer mensaje desde una firma previamente localizada y validada.
// salida debe disponer de capacidad bytes. longitudSalida = bytes recuperados.
// No se exige terminador '\0': el mensaje puede contener bytes UTF-8.
//bool extraerMensaje(const cv::Mat& imagen, long long posicion,unsigned char salida[], unsigned int capacidad,unsigned int& longitudSalida);
bool leerBitLSB(const cv::Mat& imagen, long long posicion, int& bit);
bool leerByte(const cv::Mat& imagen, long long posicion, unsigned char& valor);
bool verificarFirma(const cv::Mat& imagen, long long posicion);
bool leerLongitud(const cv::Mat& imagen, long long posicion, unsigned int& longitud);
bool validarBloque(const cv::Mat& imagen, long long posicion, unsigned int longitud);
bool intentarDecodificar(const cv::Mat& imagen, long long posInicio, long long capBits, char* msjOut, int* lenOut);

bool decodificarSecuencial(const cv::Mat& imagen, char* msjOut, int* lenOut, long long* posOut);

bool decodificarParalelo(const cv::Mat& imagen, int numHilos, char* msjOut, int* lenOut, long long* posOut);

void mostrarUbicacion(long long bitPos, int cols, const char* etiqueta);

