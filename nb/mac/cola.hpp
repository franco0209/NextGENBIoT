// nextGeNBIot: cola sin cerrojos entre dos hilos, uno que mete y otro que saca (el de radio, que no puede esperar a nadie)
#pragma once
#include <array>
#include <atomic>
#include <utility>

namespace nb::mac {

template <class T, unsigned N> class Cola {
  static_assert(N && !(N & (N - 1)), "los contadores dan la vuelta: potencia de dos");

 public:
  // Rellena el sitio siguiente. false si no lo hay sin tocar los que se quieren libres para otros
  template <class F> bool mete(F &&rellena, unsigned libres = 0) {
    const unsigned i = metidos_.load(std::memory_order_relaxed);
    if (i - sacados_.load(std::memory_order_acquire) >= N - libres) return false;
    rellena(sitios_[i % N]);
    metidos_.store(i + 1, std::memory_order_release);
    return true;
  }
  template <class F> void vacia(F &&atiende) {
    for (unsigned i = sacados_.load(std::memory_order_relaxed); i != metidos_.load(std::memory_order_acquire);) {
      atiende(std::as_const(sitios_[i % N]));
      sacados_.store(++i, std::memory_order_release);
    }
  }

 private:
  std::array<T, N> sitios_;
  std::atomic<unsigned> metidos_ = 0, sacados_ = 0;
};

}  // namespace nb::mac
