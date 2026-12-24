// nextGeNBIot: canal simulado para la subida. Ruido blanco, desfase de frecuencia, retardo, desvanecimiento plano
// (Rayleigh con espectro de Jakes) y la cuantización a enteros de 16 bits del receptor.
#pragma once
#include <algorithm>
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

// Lo que entregaría el receptor de radio a 1,92 MS/s con la misma señal: baja la portadora de 1807,5 a 457,5 kHz (45/256
// del ritmo, un número entero de vueltas por subtrama), filtra y se queda con una muestra de cada cuatro, sin retardo.
// La señal empieza al comienzo de una subtrama; de(m) da su muestra m y poner(k, s) recibe la k de salida.
template <class F, class G>
void diezmar_1920(int n, F &&de, G &&poner) {
  constexpr int M = 48;                                             // 97 coeficientes, corte a 960 kHz (Blackman)
  static const auto h = [] {
    std::array<double, 2 * M + 1> t{};
    double s = 0;
    for (int i = -M; i <= M; i++) {
      const double x = std::numbers::pi * i / 4, v = std::numbers::pi * i / (M + 1);
      s += t[size_t(i + M)] = (i ? std::sin(x) / x : 1) * (.42 + .5 * std::cos(v) + .08 * std::cos(2 * v));
    }
    for (auto &v : t) v /= s;
    return t;
  }();
  static const auto giro = [] {
    std::array<std::complex<double>, 256> t{};
    for (int i = 0; i < 256; i++) t[size_t(i)] = std::polar(1.0, -2 * std::numbers::pi * i / 256);
    return t;
  }();
  for (int k = 0; k < n / 4; k++) {
    std::complex<double> s = 0;
    for (int i = -M; i <= M; i++)
      if (const int m = 4 * k + i; m >= 0 && m < n) s += h[size_t(i + M)] * de(size_t(m)) * giro[size_t(m * 45L & 255)];
    poner(size_t(k), s);
  }
}
inline std::vector<int16_t> a_1920(const std::vector<int16_t> &iq) {
  std::vector<int16_t> y(iq.size() / 4);
  diezmar_1920(int(iq.size() / 2), [&](size_t m) { return std::complex<double>(iq[2 * m], iq[2 * m + 1]); },
               [&](size_t k, std::complex<double> s) {
                 y[2 * k] = int16_t(std::lrint(std::clamp(s.real(), -32768., 32767.)));
                 y[2 * k + 1] = int16_t(std::lrint(std::clamp(s.imag(), -32768., 32767.)));
               });
  return y;
}
inline std::vector<std::complex<float>> a_1920(const std::vector<std::complex<float>> &x) {
  std::vector<std::complex<float>> y(x.size() / 4);
  diezmar_1920(int(x.size()), [&](size_t m) { return std::complex<double>(x[m]); },
               [&](size_t k, std::complex<double> s) { y[k] = std::complex<float>(s); });
  return y;
}

// ---- Canal continuo, para el lazo cerrado (docs/ue-simulado.md) ----
// generador_canal sortea uno por transmisión: vale para medir bloques sueltos, pero en el lazo un reenvío tiene que
// encontrar el mismo desvanecimiento, solo que más tarde. Aquí el canal es función del tiempo absoluto.

struct canal_ue {
  bool activo = false;                                              // false: el módem de libro, sin canal
  double snr_ul = 60, snr_dl = 60;                                  // Es/N0 por tono de 15 kHz, en dB (como en canal::snr_db)
  double cfo = 0;                                                   // Hz, en la subida: el módem sigue la frecuencia de la bajada
  double doppler = -1;                                              // Hz; < 0: sin desvanecimiento
  uint64_t semilla = 1;
};
inline constexpr double RUIDO_LSB = 30;                             // a 7,68 MS/s, por componente; a 1,92, la mitad

// Ganancia compleja plana, de potencia media 1, en el instante t (ms): Rayleigh con espectro de Jakes o una fase fija
class desvanecimiento {
 public:
  desvanecimiento(double doppler, uint64_t semilla) : doppler_(doppler) {
    std::mt19937_64 g(semilla);
    std::uniform_real_distribution<double> u(0, 2 * std::numbers::pi);
    for (size_t i = 0; i < f0_.size(); i++) {
      fd_[i] = std::cos(u(g)) * doppler / 1000;                     // vueltas por ms
      f0_[i] = u(g);
    }
  }
  std::complex<double> en(double ms) const {
    if (doppler_ < 0) return std::polar(1.0, f0_[0]);
    std::complex<double> h = 0;
    for (size_t i = 0; i < f0_.size(); i++) h += std::polar(0.25, f0_[i] + 2 * std::numbers::pi * std::fmod(fd_[i] * ms, 1.0));
    return h;
  }

 private:
  double doppler_;
  std::array<double, 16> fd_{}, f0_{};
};

}  // namespace nb::sim
