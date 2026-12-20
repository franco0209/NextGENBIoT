// nextGeNBIot: canal simulado para la subida. Ruido blanco, desfase de frecuencia, retardo, desvanecimiento plano
// (Rayleigh con espectro de Jakes) y la cuantización a enteros de 16 bits del receptor.
#pragma once
#include <array>
#include <cmath>
#include <complex>
#include <cstdint>
#include <numbers>
#include <random>
#include <span>
#include <vector>

namespace nb::sim {

struct canal {
  double snr_db = 10;      // Es/N0 por elemento de recurso (tono de 15 kHz, un símbolo)
  double cfo = 0;          // Hz
  int retardo = 0;         // muestras a 7,68 MS/s (130 ns, 39 m de ida); el prefijo cíclico son 36
  double doppler = -1;     // Hz; < 0 = sin desvanecimiento
  double ruido = 30;       // desviación típica del ruido por componente, en LSB del convertidor
};

class generador_canal {
 public:
  explicit generador_canal(uint64_t semilla) : g_(semilla), reserva_(1 << 21) {
    std::normal_distribution<float> n;
    for (auto &v : reserva_) v = n(g_);
  }
  std::mt19937_64 &azar() { return g_; }
  double uniforme(double a, double b) { return std::uniform_real_distribution<double>(a, b)(g_); }

  // Aplica el canal a x y devuelve I/Q intercalados, con «margen» muestras de solo ruido al final.
  std::vector<int16_t> pasar(std::span<const std::complex<float>> x, const canal &c, size_t largo) {
    const double A = std::sqrt(2 * c.ruido * c.ruido * std::pow(10, c.snr_db / 10) / 512);
    const double fase = uniforme(0, 2 * std::numbers::pi), w = 2 * std::numbers::pi * c.cfo / 7.68e6;
    std::array<double, 16> fd, f0;
    for (int i = 0; i < 16; i++) { fd[i] = std::cos(uniforme(0, 2 * std::numbers::pi)); f0[i] = uniforme(0, 2 * std::numbers::pi); }
    std::vector<int16_t> y(2 * largo);
    size_t r = g_() % reserva_.size();
    std::complex<double> giro = std::polar(1.0, fase), h = 1;
    const std::complex<double> paso = std::polar(1.0, w);
    for (size_t n = 0; n < largo; n++, giro *= paso) {
      if (c.doppler >= 0 && n % 960 == 0) {                         // el canal se actualiza 8 veces por ms
        h = 0;
        for (int i = 0; i < 16; i++) h += std::polar(0.25, f0[i] + 2 * std::numbers::pi * c.doppler * fd[i] * double(n) / 7.68e6);
      }
      std::complex<double> s = 0;
      if (n >= size_t(c.retardo) && n - c.retardo < x.size()) s = std::complex<double>(x[n - c.retardo]) * giro * h * A;
      y[2 * n] = cuantizar(s.real() + c.ruido * reserva_[r]);
      y[2 * n + 1] = cuantizar(s.imag() + c.ruido * reserva_[(r + 1048573) % reserva_.size()]);
      if (++r == reserva_.size()) r = 0;
    }
    return y;
  }

 private:
  static int16_t cuantizar(double v) { return int16_t(std::lrint(v > 32767 ? 32767 : v < -32768 ? -32768 : v)); }
  std::mt19937_64 g_;
  std::vector<float> reserva_;
};

}  // namespace nb::sim
