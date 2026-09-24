#pragma once
// Registrador binario de vuelo.
//
// Escribe un registro de tamano fijo por muestra, sin cabecera ni
// separadores, de modo que Python lo lee de un tiron:
//
//     import numpy as np
//     dt = np.dtype([('t','<f8'), ('pos_n','<f8'), ...])
//     a = np.fromfile('vuelo.bin', dtype=dt)
//
// Por que binario y no CSV: a 240 Hz con 30 campos, una hora de vuelo son
// 26 millones de numeros. En texto eso es ~600 MB y varios segundos de
// parseo; en binario, 200 MB y una llamada a fromfile. Ademas el texto
// pierde precision al formatear, y aqui la comparacion con Python necesita
// los bits exactos.

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace su57 {

// Disposicion identica al dtype de numpy con que se lee (ejemplo arriba).
// `pragma pack` quita el relleno que el compilador insertaria: sin el, el
// tamano del registro en C++ y el de numpy no coinciden y todo se desalinea.
#pragma pack(push, 1)
struct FlightRecord {
    double t;                       // tiempo de simulacion [s]
    double pos_n, pos_e, pos_d;     // posicion NED [m]
    double vel_u, vel_v, vel_w;     // velocidad en ejes cuerpo [m/s]
    double qw, qx, qy, qz;          // orientacion
    double p, q, r;                 // velocidad angular [rad/s]
    double alpha, beta;             // angulos aerodinamicos [rad]
    double tas, cas, mach;          // velocidades
    double altitude, agl, vs;       // altitud [m], AGL [m], ascenso [m/s]
    double roll, pitch, yaw;        // Euler [rad]
    double nx, ny, nz;              // factores de carga [g]
    double lift, drag, thrust;      // fuerzas [N]
    double mass, fuel;              // masa y combustible [kg]
    double elevator, aileron, rudder;   // posicion de mandos [-1, 1]
    uint32_t flags;                 // bit 0 = en tierra, 1 = perdida, 2 = averia
    uint32_t _pad;                  // alineacion explicita a 8 bytes
};
#pragma pack(pop)

// 36 doubles + (flags, _pad) que ocupan otros 8 bytes = 37 palabras de 8.
// Esta comprobacion ya ha servido una vez: la cuenta a mano decia 39 y el
// compilador la corrigio antes de que un archivo mal alineado llegara al
// script de Python, donde el sintoma habria sido "los datos se ven raros".
static_assert(sizeof(FlightRecord) == 37 * 8,
              "FlightRecord debe medir 37 palabras de 8 bytes: si cambia, "
              "hay que actualizar el dtype de quien lea el registro");

class FlightLogger {
public:
    FlightLogger() = default;
    ~FlightLogger();

    // `decimation`: guarda 1 de cada N pasos. A 240 Hz, N=4 da 60 Hz, que es
    // de sobra para analizar y reduce el archivo cuatro veces.
    bool open(const std::string& path, int decimation = 4);
    void close();
    bool is_open() const { return file_ != nullptr; }

    void write(const FlightRecord& rec);
    std::size_t count() const { return written_; }

private:
    std::FILE* file_ = nullptr;
    std::vector<FlightRecord> buffer_;
    int decimation_ = 4;
    int step_ = 0;
    std::size_t written_ = 0;

    void flush();
};

}  // namespace su57
