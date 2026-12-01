#include "benchmark.h"
#include "stego_search.h"

#include <chrono>
#include <vector>
#include <algorithm>

// Ordena los tiempos y devuelve la mediana (tamano par o impar).
static double calcularMediana(std::vector<double>& tiempos)
{
    if (tiempos.empty()) return 0.0;

    std::sort(tiempos.begin(), tiempos.end());
    size_t n = tiempos.size();
    if (n % 2 == 1) return tiempos[n / 2];
    return (tiempos[n / 2 - 1] + tiempos[n / 2]) / 2.0;
}

bool medirSecuencial(const cv::Mat& imagen, int numRepeticiones, double& medianaMs, long long& posicion)
{
    if (numRepeticiones <= 0 || imagen.empty()) return false;

    std::vector<double> tiempos;
    tiempos.reserve(numRepeticiones);

    bool encontradoRef = false;
    long long posRef = -1;

    for (int i = 0; i < numRepeticiones; i++)
    {
        long long pos = -1;

        auto inicio = std::chrono::steady_clock::now();
        bool encontrado = buscarSecuencial(imagen, pos);
        auto fin = std::chrono::steady_clock::now();

        tiempos.push_back(std::chrono::duration<double, std::milli>(fin - inicio).count());

        if (!encontrado) pos = -1;

        if (i == 0)
        {
            encontradoRef = encontrado;
            posRef = pos;
        }
        else if (encontrado != encontradoRef || pos != posRef)
        {
            return false;
        }
    }

    medianaMs = calcularMediana(tiempos);
    posicion = encontradoRef ? posRef : -1;
    return true;
}

bool medirParalelo(const cv::Mat& imagen, int numHilos, int numRepeticiones, double& medianaMs, long long& posicion)
{
    if (numRepeticiones <= 0 || imagen.empty() || numHilos < 1) return false;

    std::vector<double> tiempos;
    tiempos.reserve(numRepeticiones);

    bool encontradoRef = false;
    long long posRef = -1;

    for (int i = 0; i < numRepeticiones; i++)
    {
        long long pos = -1;

        auto inicio = std::chrono::steady_clock::now();
        bool encontrado = buscarParalelo(imagen, numHilos, pos);
        auto fin = std::chrono::steady_clock::now();

        tiempos.push_back(std::chrono::duration<double, std::milli>(fin - inicio).count());

        if (!encontrado) pos = -1;

        if (i == 0)
        {
            encontradoRef = encontrado;
            posRef = pos;
        }
        else if (encontrado != encontradoRef || pos != posRef)
        {
            return false;
        }
    }

    medianaMs = calcularMediana(tiempos);
    posicion = encontradoRef ? posRef : -1;
    return true;
}

double calcularSpeedup(double tiempoSecuencial, double tiempoParalelo)
{
    if (tiempoParalelo <= 0.0) return 0.0;
    return tiempoSecuencial / tiempoParalelo;
}

double calcularEficiencia(double speedup, int numHilos)
{
    if (numHilos <= 0) return 0.0;
    return speedup / static_cast<double>(numHilos);
}
