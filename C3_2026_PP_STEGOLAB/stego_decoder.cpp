#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX

#include "stego_decoder.h"
//#include "stego_protocol.h"

#include <iostream>
#include <cstring>
#include <thread>
#include <windows.h>

using namespace std;
using namespace cv;

bool leerBitLSB(const Mat& imagen, long long pos, int& bit)
{
    if (pos < 0) return false;

    long long pixel = pos / 3;
    int comp = (int)(pos % 3);
    int fila = (int)(pixel / imagen.cols);
    int col = (int)(pixel % imagen.cols);

    if (fila >= imagen.rows || col >= imagen.cols) return false;

    Vec3b color = imagen.at<Vec3b>(fila, col);
    bit = color[comp] & 1;
    return true;
}

bool leerByte(const Mat& imagen, long long pos, unsigned char& valor)
{
    valor = 0;
    for (int i = 0; i < 8; i++)
    {
        int bit;
        if (!leerBitLSB(imagen, pos + i, bit)) return false;
        valor = (unsigned char)((valor << 1) | bit);
    }
    return true;
}

bool verificarFirma(const Mat& imagen, long long pos)
{
    unsigned char c;
    if (!leerByte(imagen, pos, c) || c != 'S') return false;
    if (!leerByte(imagen, pos + 8, c) || c != 'T') return false;
    if (!leerByte(imagen, pos + 16, c) || c != 'E') return false;
    if (!leerByte(imagen, pos + 24, c) || c != 'G') return false;
    return true;
}

bool leerLongitud(const Mat& imagen, long long pos, unsigned int& longitud)
{
    longitud = 0;
    for (int i = 0; i < 4; i++)
    {
        unsigned char b;
        if (!leerByte(imagen, pos + i * 8, b)) return false;
        longitud = (longitud << 8) | b;
    }
    return true;
}

bool validarBloque(const Mat& imagen, long long pos, unsigned int longitud)
{
    long long capBits = (long long)imagen.rows * imagen.cols * 3;
    if (pos < 0) return false;
    if (longitud == 0) return false;
    if (pos + 64 + static_cast<long long>(longitud) * 8 > capBits) return false;
    return true;
}

static bool esImprimible(unsigned char c)
{
    return (c >= 32 && c <= 126) || c == '\n' || c == '\t' || c == '\r';
}

bool intentarDecodificar(const Mat& imagen, long long posInicio, long long capBits, char* msjOut, int* lenOut)
{
    if (posInicio + 64 > capBits) return false;
    if (!verificarFirma(imagen, posInicio)) return false;

    unsigned int longitud;
    if (!leerLongitud(imagen, posInicio + 32, longitud)) return false;
    if (!validarBloque(imagen, posInicio, longitud)) return false;

    for (unsigned int i = 0; i < longitud; i++)
    {
        unsigned char c;
        if (!leerByte(imagen, posInicio + 64 + (long long)i * 8, c)) return false;
        msjOut[i] = (char)c;
    }
    msjOut[longitud] = '\0';

    int ok = 0;
    for (unsigned int i = 0; i < longitud; i++)
        if (esImprimible((unsigned char)msjOut[i])) ok++;

    if (ok * 10 < (int)longitud * 9) return false;

    *lenOut = (int)longitud;
    return true;
}

bool decodificarSecuencial(const Mat& imagen, char* msjOut, int* lenOut, long long* posOut)
{
    long long capBits = (long long)imagen.rows * imagen.cols * 3;
    long long totalPos = capBits - 64 + 1;

    for (long long p = 0; p < totalPos; p++)
    {
        if (intentarDecodificar(imagen, p, capBits, msjOut, lenOut))
        {
            *posOut = p;
            return true;
        }
    }
    return false;
}

struct ContextoHilos {
    const Mat* imagen;
    long long capBits;
    volatile LONG ganador;
    char mensajeGanador[10000];
    long long posGanadora;
    int longitudGanadora;
};

static void workerHilo(ContextoHilos* ctx, int tid, long long ini, long long fin)
{
    char temp[10000];
    int lenTemp = 0;

    for (long long p = ini; p < fin; p++)
    {
        if (ctx->ganador != -1) return;

        if (intentarDecodificar(*(ctx->imagen), p, ctx->capBits, temp, &lenTemp))
        {
            if (InterlockedCompareExchange(&(ctx->ganador), tid, -1) == -1)
            {
                for (int i = 0; i <= lenTemp; i++)
                    ctx->mensajeGanador[i] = temp[i];
                ctx->posGanadora = p;
                ctx->longitudGanadora = lenTemp;
            }
            return;
        }
    }
}

bool decodificarParalelo(const Mat& imagen, int numHilos, char* msjOut, int* lenOut, long long* posOut)
{
    if (numHilos < 1) numHilos = 1;

    ContextoHilos* ctx = new ContextoHilos();
    ctx->imagen = &imagen;
    ctx->capBits = (long long)imagen.rows * imagen.cols * 3;
    ctx->ganador = -1;
    ctx->posGanadora = -1;

    long long totalPos = ctx->capBits - 64 + 1;

    std::thread* hilos = new std::thread[numHilos];

    for (int t = 0; t < numHilos; t++)
    {
        long long ini = (totalPos * t) / numHilos;
        long long fin = (totalPos * (t + 1)) / numHilos;
        hilos[t] = std::thread(workerHilo, ctx, t, ini, fin);
    }

    for (int t = 0; t < numHilos; t++) hilos[t].join();

    bool exito = false;
    if (ctx->ganador != -1)
    {
        int i = 0;
        while (ctx->mensajeGanador[i] != '\0')
        {
            msjOut[i] = ctx->mensajeGanador[i];
            i++;
        }
        msjOut[i] = '\0';

        *lenOut = ctx->longitudGanadora;
        *posOut = ctx->posGanadora;
        exito = true;
    }

    delete[] hilos;
    delete ctx;
    return exito;
}

void mostrarUbicacion(long long bitPos, int cols, const char* etiqueta)
{
    long long pixel = bitPos / 3;
    int comp = (int)(bitPos % 3);
    int fila = (int)(pixel / cols);
    int col = (int)(pixel % cols);

    const char* canal[3] = { "B", "G", "R" };
    cout << etiqueta << ": bit " << bitPos << " | pixel (" << fila << "," << col << ") | canal " << canal[comp] << "\n";
}
