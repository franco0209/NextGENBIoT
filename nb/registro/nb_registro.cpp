// nextGeNBIot: ver nb_registro.h
#include "nb_registro.h"
#include <algorithm>
#include <array>
#include <cstdarg>
#include <cstdio>

namespace {
struct Capa { const char *nombre; int nivel, detalle; };
constexpr int MEDIO = NB_LOG_COLOR | NB_LOG_CAPA | NB_LOG_NIVEL;

std::array<Capa, NB_LOG_CAPAS> capas{{{"PHY", NB_LOG_INFO, MEDIO}, {"MAC", NB_LOG_INFO, MEDIO}, {"RRC", NB_LOG_INFO, MEDIO},
                                      {"S1AP", NB_LOG_DETALLE, MEDIO | NB_LOG_FUNCION}, {"HW", NB_LOG_INFO, MEDIO},
                                      {"ENB", NB_LOG_INFO, MEDIO}}};
Capa todas{"", NB_LOG_INFO, MEDIO};

struct Aspecto { char letra; const char *color; };
constexpr const char *ROJO = "\033[1;31m", *NARANJA = "\033[93m", *AZUL = "\033[34m", *NORMAL = "\033[0m";
constexpr std::array<Aspecto, 10> aspecto{{{'G', ROJO}, {'A', ROJO}, {'C', ROJO}, {'E', ROJO}, {'W', NARANJA}, {'N', AZUL},
                                           {'I', ""}, {'D', ""}, {'F', ""}, {'T', ""}}};
}  // namespace

#define EXPORTA extern "C" __attribute__((visibility("default")))

EXPORTA void nb_log_tope(int nivel, int detalle) { todas.nivel = nivel, todas.detalle = detalle; }
EXPORTA void nb_log_de_capa(nb_log_capa_t capa, int nivel, int detalle) { capas[capa].nivel = nivel, capas[capa].detalle = detalle; }

EXPORTA void nb_registrar(nb_log_capa_t capa, int nivel, const char *archivo, int linea, const char *funcion, const char *formato, ...) {
  const Capa &c = capas[capa];
  if (nivel > std::min(c.nivel, todas.nivel)) return;
  const Aspecto &a = aspecto[std::size_t(nivel)];
  const int que = c.detalle | todas.detalle;
  const bool color = que & NB_LOG_COLOR && *a.color;

  char b[1500];
  std::size_t n = 0;
  auto pon = [&](const char *f, auto... x) {
    if constexpr (sizeof...(x) > 0) n += std::size_t(std::snprintf(b + n, sizeof b - n, f, x...));
    else n += std::size_t(std::snprintf(b + n, sizeof b - n, "%s", f));
    n = std::min(n, sizeof b - 1);                       // lo que no cabe se corta
  };
  if (color) pon(a.color);
  if (que & NB_LOG_CAPA) pon("[%s]", c.nombre);
  if (que & NB_LOG_NIVEL) pon("[%c]", a.letra);
  if (que & NB_LOG_FUNCION) pon("[%s] ", funcion);
  if (que & NB_LOG_SITIO) pon("[%s:%d]", archivo, linea);
  va_list x;
  va_start(x, formato);
  n = std::min(n + std::size_t(std::max(0, std::vsnprintf(b + n, sizeof b - n, formato, x))), sizeof b - 1);
  va_end(x);
  if (color) pon(NORMAL);
  std::fwrite(b, 1, n, stdout);                          // de una vez: el cerrojo de stdout no deja que se mezclen dos líneas
}
