#include <opencv2/opencv.hpp>
#include <thread>
#include <atomic>
#include <vector>

using namespace cv;

#include "stego_search.h"
#include "stego_protocol.h"

// Verifica firma, longitud y validez del bloque en pos.
static bool esCandidatoValido(const cv::Mat& imagen, long long pos)
{
    if (!verificarFirma(imagen, pos)) return false;

    unsigned int longitud = 0;
    if (!leerLongitud(imagen, pos + 32, longitud)) return false;

    return validarBloque(imagen, pos, longitud);
}

// Verifica formato CV_8UC3 y capacidad minima para la cabecera (64 bits).
static bool validarImagen(const cv::Mat& imagen, long long& totalBits)
{
    if (imagen.empty() || imagen.type() != CV_8UC3) return false;

    totalBits = static_cast<long long>(imagen.rows) * imagen.cols * 3;
    return totalBits >= 64;
}

bool buscarSecuencial(const cv::Mat& imagen, long long& posicion)
{
    long long totalBits = 0;
    if (!validarImagen(imagen, totalBits)) return false;

    const long long ultimaPos = totalBits - 64;
    for (long long pos = 0; pos <= ultimaPos; pos++)
    {
        if (esCandidatoValido(imagen, pos))
        {
            posicion = pos;
            return true;
        }
    }
    return false;
}

// Recorre el subrango [ini, fin] asignado a un hilo.
static void buscarEnRango(const cv::Mat& imagen, long long ini, long long fin,
                          std::atomic<long long>& mejorPosicion)
{
    for (long long pos = ini; pos <= fin; pos++)
    {
        // Poda si otro hilo ya encontro un candidato en una posicion menor.
        if (pos >= mejorPosicion.load(std::memory_order_relaxed)) return;

        if (esCandidatoValido(imagen, pos))
        {
            // Actualiza atomicamente conservando la menor posicion.
            long long actual = mejorPosicion.load(std::memory_order_relaxed);
            while (pos < actual &&
                   !mejorPosicion.compare_exchange_weak(actual, pos,
                                                        std::memory_order_relaxed,
                                                        std::memory_order_relaxed))
            {
            }
            return;
        }
    }
}

bool buscarParalelo(const cv::Mat& imagen, int numHilos, long long& posicion)
{
    long long totalBits = 0;
    if (!validarImagen(imagen, totalBits)) return false;

    if (numHilos <= 1) return buscarSecuencial(imagen, posicion);

    const long long totalPos = totalBits - 64 + 1;
    if (static_cast<long long>(numHilos) > totalPos)
        numHilos = static_cast<int>(totalPos);

    std::atomic<long long> mejorPosicion(totalBits);
    std::vector<std::thread> hilos;
    hilos.reserve(numHilos);

    for (int t = 0; t < numHilos; t++)
    {
        long long ini = (totalPos * t) / numHilos;
        long long fin = (totalPos * (t + 1)) / numHilos - 1;
        hilos.emplace_back(buscarEnRango, std::cref(imagen), ini, fin,
                           std::ref(mejorPosicion));
    }

    for (auto& h : hilos) h.join();

    long long resultado = mejorPosicion.load();
    if (resultado < totalBits)
    {
        posicion = resultado;
        return true;
    }
    return false;
}
