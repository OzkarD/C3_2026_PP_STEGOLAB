// windows.h primero (con NOMINMAX) y ANTES de 'using namespace cv' para evitar
// ambiguedades conocidas (p. ej. ACCESS_MASK) entre la API de Windows y OpenCV.
#define NOMINMAX
#include <windows.h>

#include <opencv2/opencv.hpp>
#include <iostream>
#include <iomanip>
#include <string>
#include <vector>
#include <thread>

// NOTA: stego_protocol.h declara funciones con 'Mat' sin el prefijo 'cv::'.
// Este using se coloca ANTES de incluirlo para que este archivo compile sin
// modificar el header.
using namespace cv;

#include "stego_protocol.h"
#include "stego_search.h"
#include "benchmark.h"

// ---------------------------------------------------------------------------
// Utilidades de entrada por consola
// ---------------------------------------------------------------------------

static std::string recortar(const std::string& s)
{
    size_t ini = s.find_first_not_of(" \t\r\n");
    if (ini == std::string::npos) return "";
    size_t fin = s.find_last_not_of(" \t\r\n");
    return s.substr(ini, fin - ini + 1);
}

// Lee una ruta y elimina comillas (por si se pego "C:\...\img.png").
static std::string leerRuta(const std::string& prompt)
{
    std::cout << prompt;
    std::string linea;
    std::getline(std::cin, linea);

    std::string limpia;
    for (char c : linea)
        if (c != '"') limpia += c;
    return recortar(limpia);
}

// Lee un entero; si la linea esta vacia o es invalida devuelve valorDefecto.
static int leerEntero(const std::string& prompt, int valorDefecto)
{
    std::cout << prompt;
    std::string linea;
    std::getline(std::cin, linea);
    linea = recortar(linea);
    if (linea.empty()) return valorDefecto;

    try
    {
        size_t usados = 0;
        int v = std::stoi(linea, &usados);
        if (usados != linea.size()) return valorDefecto;
        return v;
    }
    catch (...)
    {
        return valorDefecto;
    }
}

static bool leerPosicion(const std::string& prompt, long long valorDefecto, long long& valorOut)
{
    std::cout << prompt;
    std::string linea;
    std::getline(std::cin, linea);
    linea = recortar(linea);
    if (linea.empty())
    {
        valorOut = valorDefecto;
        return true;
    }

    try
    {
        size_t usados = 0;
        long long v = std::stoll(linea, &usados);
        if (usados != linea.size()) return false;
        valorOut = v;
        return true;
    }
    catch (...)
    {
        return false;
    }
}

// Carga una imagen en BGR y valida CV_8UC3.
static bool cargarImagen(const std::string& ruta, cv::Mat& img)
{
    img = cv::imread(ruta, cv::IMREAD_COLOR);
    if (img.empty())
    {
        std::cout << "ERROR: no se pudo abrir la imagen: " << ruta << "\n";
        return false;
    }
    if (img.type() != CV_8UC3)
    {
        std::cout << "ERROR: la imagen no es CV_8UC3 (BGR 8 bits por canal).\n";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Funciones auxiliares solicitadas
// ---------------------------------------------------------------------------

static bool extraerMensajeExacto(const cv::Mat& imagen, long long posInicio,
                                 std::string& mensajeOut, unsigned int& longitudOut)
{
    mensajeOut.clear();
    longitudOut = 0;

    if (!leerLongitud(imagen, posInicio + 32, longitudOut)) return false;
    if (!validarBloque(imagen, posInicio, longitudOut)) return false;

    mensajeOut.reserve(longitudOut);
    for (unsigned int i = 0; i < longitudOut; i++)
    {
        unsigned char byte = 0;
        if (!leerByte(imagen, posInicio + 64 + static_cast<long long>(i) * 8, byte))
            return false;
        mensajeOut.push_back(static_cast<char>(byte));
    }
    return true;
}

static void mostrarInfoImagen(const std::string& ruta, const cv::Mat& img)
{
    long long componentes = static_cast<long long>(img.rows) * img.cols * 3;

    std::cout << "\n--- Informacion de la imagen ---\n";
    std::cout << "Ruta        : " << ruta << "\n";
    std::cout << "Dimensiones : " << img.cols << " x " << img.rows << " (ancho x alto)\n";
    std::cout << "Canales     : " << img.channels() << "\n";
    std::cout << "Tipo        : " << (img.type() == CV_8UC3 ? "CV_8UC3" : "NO es CV_8UC3") << "\n";
    std::cout << "Componentes : " << componentes << " (rows * cols * 3)\n";
}

static void mostrarDetallePosicion(long long pos, int cols, unsigned int longitud)
{
    const char* canales[3] = { "B", "G", "R" };
    long long pixel = pos / 3;
    int canal = static_cast<int>(pos % 3);
    long long fila = pixel / cols;
    long long columna = pixel % cols;
    long long bitsUsados = (8LL + longitud) * 8;

    std::cout << "\n--- Detalle de la posicion ---\n";
    std::cout << "Posicion inicial : " << pos << " (indice 0-based)\n";
    std::cout << "Fila             : " << fila << "\n";
    std::cout << "Columna          : " << columna << "\n";
    std::cout << "Canal            : " << canales[canal] << "\n";
    std::cout << "Longitud         : " << longitud << " bytes\n";
    std::cout << "Bits totales     : " << bitsUsados << " ((8 + longitud) * 8)\n";
}

// Imprime los primeros bytes del mensaje en hexadecimal.
static void mostrarHex(const std::string& datos, size_t maxBytes)
{
    size_t n = datos.size() < maxBytes ? datos.size() : maxBytes;
    std::cout << "Primeros " << n << " bytes (hex): ";
    std::ios oldState(nullptr);
    oldState.copyfmt(std::cout);
    for (size_t i = 0; i < n; i++)
    {
        std::cout << std::hex << std::uppercase << std::setw(2) << std::setfill('0')
                  << static_cast<int>(static_cast<unsigned char>(datos[i])) << ' ';
    }
    std::cout.copyfmt(oldState);
    if (datos.size() > n) std::cout << "...";
    std::cout << "\n";
}

static int hilosPorDefecto()
{
    unsigned int hc = std::thread::hardware_concurrency();
    return hc > 0 ? static_cast<int>(hc) : 4;
}

// ---------------------------------------------------------------------------
// Opcion 1: analizar y decodificar
// ---------------------------------------------------------------------------

static void opcionDecodificar()
{
    std::string ruta = leerRuta("\nRuta de la imagen: ");
    if (ruta.empty())
    {
        std::cout << "ERROR: ruta vacia.\n";
        return;
    }

    cv::Mat img;
    if (!cargarImagen(ruta, img)) return;
    mostrarInfoImagen(ruta, img);

    int defecto = hilosPorDefecto();
    int numHilos = leerEntero("\nNumero de hilos para la busqueda paralela [" +
                              std::to_string(defecto) + "]: ", defecto);
    if (numHilos < 1) numHilos = 1;

    long long posSec = -1, posPar = -1;
    bool encSec = buscarSecuencial(img, posSec);
    bool encPar = buscarParalelo(img, numHilos, posPar);

    std::cout << "\nSecuencial : " << (encSec ? "encontrado en " + std::to_string(posSec) : "sin firma") << "\n";
    std::cout << "Paralelo   : " << (encPar ? "encontrado en " + std::to_string(posPar) : "sin firma")
              << " (" << numHilos << " hilos)\n";

    if (encSec != encPar || (encSec && posSec != posPar))
    {
        std::cout << "ERROR: los resultados secuencial y paralelo NO coinciden.\n";
        return;
    }
    std::cout << "Consistencia: OK (mismo resultado y misma posicion)\n";

    if (!encSec)
    {
        std::cout << "\nLa imagen NO contiene una firma STEG valida.\n";
        return;
    }

    std::string mensaje;
    unsigned int longitud = 0;
    if (!extraerMensajeExacto(img, posSec, mensaje, longitud))
    {
        std::cout << "ERROR: no se pudo extraer el mensaje en la posicion encontrada.\n";
        return;
    }

    mostrarDetallePosicion(posSec, img.cols, longitud);
    std::cout << "\n--- Mensaje recuperado (" << mensaje.size() << " bytes) ---\n";
    std::cout << mensaje << "\n";
    std::cout << "-----------------------------------\n";
    mostrarHex(mensaje, 32);
}

// ---------------------------------------------------------------------------
// Opcion 2: benchmark
// ---------------------------------------------------------------------------

static void imprimirFila(const std::string& modo, long long pos, double ms,
                         double speedup, double eficienciaPct)
{
    std::cout << std::left << std::setw(14) << modo << " | "
              << std::right << std::setw(12) << pos << " | "
              << std::setw(14) << std::fixed << std::setprecision(3) << ms << " | "
              << std::setw(9) << std::setprecision(3) << speedup << " | "
              << std::setw(14) << std::setprecision(2) << eficienciaPct << "\n";
}

static void opcionBenchmark()
{
    std::string ruta = leerRuta("\nRuta de la imagen: ");
    if (ruta.empty())
    {
        std::cout << "ERROR: ruta vacia.\n";
        return;
    }

    cv::Mat img;
    if (!cargarImagen(ruta, img)) return;
    mostrarInfoImagen(ruta, img);

    int reps = leerEntero("\nNumero de repeticiones [5]: ", 5);
    if (reps < 1)
    {
        std::cout << "Valor invalido; se usaran 5 repeticiones.\n";
        reps = 5;
    }

    // Siempre 1, 2, 4 y 8; se agrega hardware_concurrency si es distinto.
    std::vector<int> listaHilos = { 1, 2, 4, 8 };
    int hc = static_cast<int>(std::thread::hardware_concurrency());
    if (hc > 0 && hc != 1 && hc != 2 && hc != 4 && hc != 8) listaHilos.push_back(hc);

    std::cout << "\nEjecutando benchmark (" << reps << " repeticiones por modo)...\n";

    double msSec = 0.0;
    long long posSec = -1;
    if (!medirSecuencial(img, reps, msSec, posSec))
    {
        std::cout << "ERROR: resultados inconsistentes en la medicion secuencial.\n";
        return;
    }

    std::cout << "\n" << std::left << std::setw(14) << "Modo/Hilos" << " | "
              << std::right << std::setw(12) << "Posicion" << " | "
              << std::setw(14) << "Mediana (ms)" << " | "
              << std::setw(9) << "Speedup" << " | "
              << std::setw(14) << "Eficiencia (%)" << "\n";
    std::cout << std::string(14 + 3 + 12 + 3 + 14 + 3 + 9 + 3 + 14, '-') << "\n";

    std::ios oldState(nullptr);
    oldState.copyfmt(std::cout);

    imprimirFila("Secuencial", posSec, msSec, 1.0, 100.0);

    for (int h : listaHilos)
    {
        double msPar = 0.0;
        long long posPar = -1;
        if (!medirParalelo(img, h, reps, msPar, posPar))
        {
            std::cout.copyfmt(oldState);
            std::cout << "Paralelo " << h << " hilos: ERROR (resultados inconsistentes)\n";
            continue;
        }

        double sp = calcularSpeedup(msSec, msPar);
        double ef = calcularEficiencia(sp, h) * 100.0;
        imprimirFila("Paralelo " + std::to_string(h), posPar, msPar, sp, ef);

        if (posPar != posSec)
        {
            std::cout.copyfmt(oldState);
            std::cout << "  ADVERTENCIA: la posicion difiere de la secuencial.\n";
        }
    }

    std::cout.copyfmt(oldState);
    std::cout << "\n(Posicion -1 = no se encontro firma STEG valida)\n";
}

// ---------------------------------------------------------------------------
// Opcion 3: prueba automatica de C:\ImagenesStego
// ---------------------------------------------------------------------------

static void opcionPruebaAutomatica()
{
    const std::string carpeta = "C:\\ImagenesStego\\";
    const std::vector<std::string> archivos = {
        "TestImage_1.png", "TestImage_1_STEG.png",
        "TestImage_2.png", "TestImage_2_STEG.png",
        "TestImage_3.png", "TestImage_3_STEG.png"
    };
    const int numHilos = 4;
    const char* canales[3] = { "B", "G", "R" };

    std::cout << "\n=== Prueba automatica: " << carpeta << " (paralelo con "
              << numHilos << " hilos) ===\n";

    for (const std::string& nombre : archivos)
    {
        std::string ruta = carpeta + nombre;
        std::cout << "\nArchivo : " << nombre << "\n";

        cv::Mat img = cv::imread(ruta, cv::IMREAD_COLOR);
        if (img.empty())
        {
            std::cout << "  ERROR: no se pudo abrir.\n";
            continue;
        }
        if (img.type() != CV_8UC3)
        {
            std::cout << "  ERROR: no es CV_8UC3.\n";
            continue;
        }

        long long posSec = -1, posPar = -1;
        bool encSec = buscarSecuencial(img, posSec);
        bool encPar = buscarParalelo(img, numHilos, posPar);
        bool consistente = (encSec == encPar) && (!encSec || posSec == posPar);

        std::cout << "  Consistencia sec/par : " << (consistente ? "OK" : "FALLO") << "\n";
        std::cout << "  Firma STEG           : " << (encSec ? "SI" : "NO") << "\n";

        if (!encSec) continue;

        long long pixel = posSec / 3;
        std::cout << "  Posicion             : " << posSec
                  << " (fila " << (pixel / img.cols)
                  << ", col " << (pixel % img.cols)
                  << ", canal " << canales[posSec % 3] << ")\n";

        std::string mensaje;
        unsigned int longitud = 0;
        if (extraerMensajeExacto(img, posSec, mensaje, longitud))
        {
            std::cout << "  Longitud             : " << longitud << " bytes\n";
            std::cout << "  Mensaje              : " << mensaje << "\n";
        }
        else
        {
            std::cout << "  ERROR: no se pudo extraer el mensaje.\n";
        }
    }
}

// ---------------------------------------------------------------------------
// Opcion 4: ocultar mensaje en una imagen (generar PNG)
// ---------------------------------------------------------------------------

static bool terminaEnPng(const std::string& ruta)
{
    if (ruta.size() < 4) return false;
    std::string ext = ruta.substr(ruta.size() - 4);
    for (char& c : ext)
    {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    }
    return ext == ".png";
}

static void opcionOcultarMensaje()
{
    std::string rutaBase = leerRuta("\nRuta de la imagen base: ");
    if (rutaBase.empty())
    {
        std::cout << "ERROR: ruta vacia.\n";
        return;
    }

    cv::Mat img;
    if (!cargarImagen(rutaBase, img)) return;
    mostrarInfoImagen(rutaBase, img);

    long long capBits = static_cast<long long>(img.rows) * img.cols * 3;
    if (capBits < 64)
    {
        std::cout << "ERROR: la imagen es demasiado pequena para la cabecera STEG.\n";
        return;
    }

    std::cout << "\nMensaje a ocultar: ";
    std::string mensaje;
    std::getline(std::cin, mensaje);
    if (mensaje.empty())
    {
        std::cout << "ERROR: el mensaje no puede estar vacio.\n";
        return;
    }

    long long maxBytes = (capBits - 64) / 8;
    if (static_cast<unsigned long long>(mensaje.size()) > static_cast<unsigned long long>(maxBytes) ||
        mensaje.size() > 0xFFFFFFFFULL)
    {
        std::cout << "ERROR: el mensaje excede la capacidad de la imagen (max "
                  << maxBytes << " bytes).\n";
        return;
    }

    long long bitsNecesarios = 64 + static_cast<long long>(mensaje.size()) * 8;
    long long maxPosInicio = capBits - bitsNecesarios;

    long long posInicio = 0;
    if (!leerPosicion("\nPosicion inicial en bits [0] (max " +
                      std::to_string(maxPosInicio) + "): ", 0, posInicio))
    {
        std::cout << "ERROR: posicion inicial invalida.\n";
        return;
    }

    if (posInicio < 0 || posInicio > maxPosInicio)
    {
        std::cout << "ERROR: la posicion inicial debe estar entre 0 y "
                  << maxPosInicio << " para que quepa el bloque completo.\n";
        return;
    }

    std::string rutaSalida = leerRuta("\nRuta de salida del archivo PNG: ");
    if (rutaSalida.empty())
    {
        std::cout << "ERROR: ruta de salida vacia.\n";
        return;
    }
    if (!terminaEnPng(rutaSalida))
    {
        rutaSalida += ".png";
    }

    cv::Mat modificada = img.clone();
    long long pos = posInicio;

    const char firma[] = "STEG";
    for (int i = 0; i < 4; i++)
    {
        ocultarByte(modificada, pos, static_cast<unsigned char>(firma[i]));
    }

    unsigned int longitud = static_cast<unsigned int>(mensaje.size());
    for (int i = 3; i >= 0; i--)
    {
        unsigned char b = static_cast<unsigned char>((longitud >> (i * 8)) & 0xFF);
        ocultarByte(modificada, pos, b);
    }

    for (unsigned int i = 0; i < longitud; i++)
    {
        ocultarByte(modificada, pos, static_cast<unsigned char>(mensaje[i]));
    }

    if (!cv::imwrite(rutaSalida, modificada))
    {
        std::cout << "ERROR: no se pudo guardar la imagen en: " << rutaSalida << "\n";
        return;
    }

    std::cout << "\nImagen guardada correctamente en: " << rutaSalida << "\n";
    mostrarDetallePosicion(posInicio, modificada.cols, longitud);
}

// ---------------------------------------------------------------------------
// main
// ---------------------------------------------------------------------------

int main(int argc, char* argv[])
{
    (void)argc;
    (void)argv;

    SetConsoleOutputCP(65001);
    SetConsoleCP(65001);

    while (true)
    {
        std::cout << "\n==============================================\n";
        std::cout << "  STEGOLAB - Busqueda esteganografica LSB\n";
        std::cout << "==============================================\n";
        std::cout << " 1. Analizar y decodificar una imagen\n";
        std::cout << " 2. Ejecutar Benchmark (Secuencial vs Paralelo)\n";
        std::cout << " 3. Prueba automatica de C:\\ImagenesStego\n";
        std::cout << " 4. Ocultar un mensaje en una imagen (generar PNG)\n";
        std::cout << " 5. Salir\n";

        int opcion = leerEntero("Opcion: ", -1);

        switch (opcion)
        {
        case 1: opcionDecodificar(); break;
        case 2: opcionBenchmark(); break;
        case 3: opcionPruebaAutomatica(); break;
        case 4: opcionOcultarMensaje(); break;
        case 5:
            std::cout << "Saliendo...\n";
            return 0;
        default:
            std::cout << "Opcion invalida.\n";
            break;
        }
    }
}
