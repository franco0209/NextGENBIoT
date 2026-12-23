// Pruebas del enlace S1 (nb/s1ap) sin sockets, ASN.1 ni reloj de verdad.
//   g++ -std=c++20 -O1 -g -fsanitize=address,undefined -Wall -Wextra -Werror nb/pruebas/s1ap.cpp nb/s1ap/nb_s1ap.cpp -o /tmp/s1ap && /tmp/s1ap
#include "../s1ap/nb_s1ap.h"
#include <cstdio>
#include <map>
#include <random>
#include <string>
#include <vector>

static std::string hecho;
static void pon(const std::string &s) { hecho += (hecho.empty() ? "" : " ") + s; }
static std::string s(long v) { return std::to_string(v); }
static bool nadie = false;            // conectar falla en el acto
static int64_t reloj = 0;

static const nb_s1ap_salida_t salida = {
  .conectar = [] { pon("conecta"); if (nadie) nb_s1ap_caido(reloj); },
  .cerrar = [] { pon("cierra"); },
  .pedir_setup = [] { pon("setup"); },
  .servicio = [](int h) { pon("servicio(" + s(h) + ")"); },
  .soltar = [](uint32_t e) { pon("suelta(" + s(e) + ")"); nb_s1ap_cerrar(e, nullptr); },   // como si el RRC contestara al momento
  .pedir_liberacion = [](const nb_s1ap_conexion_t *c) { pon("pide(" + s(c->enb) + "," + s(c->mme) + ")"); },
};

static int fallos = 0, vistos = 0;
static void es(int linea, const std::string &e) {
  vistos++;
  if (hecho != e) { printf("línea %d:\n  esperado: %s\n  hecho:    %s\n", linea, e.c_str(), hecho.c_str()); fallos++; }
  hecho.clear();
}
#define ES(x) es(__LINE__, x)
#define CIERTO(c) do { vistos++; if (!(c)) { printf("línea %d: no se cumple %s\n", __LINE__, #c); fallos++; } } while (0)

static void en_servicio(uint16_t flujos = 3) {
  nb_s1ap_iniciar(&salida); nadie = false; reloj = 0;
  nb_s1ap_arrancar(); nb_s1ap_asociado(flujos, 0); nb_s1ap_setup(1, 0, 0);
  hecho.clear();
}

static std::vector<uint8_t> hexa(const char *x) {
  std::vector<uint8_t> v;
  for (unsigned b; sscanf(x, "%2x", &b) == 1; x += 2) v.push_back((uint8_t)b);
  return v;
}

int main() {
  CIERTO(!nb_s1ap_abrir(1) && nb_s1ap_reloj(0) == -1 && !nb_s1ap_en_servicio());   // sin iniciar
  nb_s1ap_salida_t coja = salida; coja.soltar = nullptr;
  CIERTO(nb_s1ap_iniciar(&coja) == -1);

  // El MME aún no ha arrancado: se insiste cada 2 s hasta que está
  nb_s1ap_iniciar(&salida); nadie = true;
  nb_s1ap_arrancar();                       ES("conecta cierra");
  CIERTO(nb_s1ap_reloj(500) == 1500);       ES("");
  for (reloj = 2000; reloj <= 60000; reloj += 2000) { nb_s1ap_reloj(reloj); ES("conecta cierra"); }
  nadie = false; reloj = 62000;
  CIERTO(nb_s1ap_reloj(62000) == -1);       ES("conecta");
  nb_s1ap_arrancar();                       ES("");
  CIERTO(!nb_s1ap_en_servicio() && !nb_s1ap_abrir(1));
  nb_s1ap_asociado(10, 62100);              ES("setup");
  nb_s1ap_asociado(10, 62100);              ES("");
  nb_s1ap_setup(1, 0, 62200);               ES("servicio(1)");
  nb_s1ap_setup(1, 0, 62200);               ES("");
  CIERTO(nb_s1ap_en_servicio() && nb_s1ap_reloj(99999999) == -1);

  // S1 Setup Failure: se repite por la misma asociación. Sin respuesta en 10 s: a empezar
  nb_s1ap_iniciar(&salida); nb_s1ap_arrancar(); nb_s1ap_asociado(2, 0); hecho.clear();
  nb_s1ap_setup(0, 5000, 100);              CIERTO(nb_s1ap_reloj(5099) == 1);  ES("");
  CIERTO(nb_s1ap_reloj(5100) == 10000);     ES("setup");
  nb_s1ap_setup(0, 0, 5200);                CIERTO(nb_s1ap_reloj(5200) == 1000); ES("");
  nb_s1ap_reloj(6200);                      ES("setup");
  CIERTO(nb_s1ap_reloj(16200) == 2000);     ES("cierra");
  nb_s1ap_reloj(18200);                     ES("conecta");

  // Se cae con módems dentro: se sueltan todos los que quedan, una sola vez, y el enlace vuelve
  en_servicio();
  const nb_s1ap_conexion_t *c = nb_s1ap_abrir(70); CIERTO(c && c->flujo == 1 && !c->hay_mme);
  c = nb_s1ap_abrir(71);                    CIERTO(c && c->flujo == 2);
  c = nb_s1ap_abrir(72);                    CIERTO(c && c->flujo == 1);
  CIERTO(!nb_s1ap_abrir(70));               ES("");
  CIERTO(nb_s1ap_del_mme(71, 0xFFFFFFFF));
  nb_s1ap_perdida(72);
  nb_s1ap_caido(1000);                      ES("cierra servicio(0) suelta(70) suelta(71)");
  nb_s1ap_caido(1000);                      ES("");
  CIERTO(!nb_s1ap_abrir(80) && !nb_s1ap_del_mme(71, 1) && !nb_s1ap_del_rrc(71) && !nb_s1ap_cerrar(71, nullptr));
  nb_s1ap_reloj(3000);                      ES("conecta");
  nb_s1ap_asociado(1, 3000); nb_s1ap_setup(1, 0, 3000); ES("setup servicio(1)");
  c = nb_s1ap_abrir(80);                    CIERTO(c && c->flujo == 0);   // solo hay un flujo

  // Identidades: el par tiene que cuadrar y un 0 vale como cualquier otro número
  en_servicio();
  nb_s1ap_abrir(5); nb_s1ap_abrir(6);
  CIERTO(!nb_s1ap_del_rrc(5) && !nb_s1ap_por_mme(0));
  c = nb_s1ap_del_mme(5, 0);                CIERTO(c && c->hay_mme && c->mme == 0);
  CIERTO(nb_s1ap_del_rrc(5) && nb_s1ap_por_mme(0)->enb == 5 && !nb_s1ap_del_rrc(6));
  CIERTO(!nb_s1ap_del_mme(5, 9) && !nb_s1ap_del_mme(99, 0));
  nb_s1ap_conexion_t era;
  CIERTO(nb_s1ap_cerrar(5, &era) && era.enb == 5 && !nb_s1ap_cerrar(5, &era) && !nb_s1ap_por_mme(0));

  // El módem desaparece: se pide una vez; si el MME no había contestado, cuando conteste
  nb_s1ap_abrir(7); nb_s1ap_del_mme(7, 70);
  nb_s1ap_perdida(7);                       ES("pide(7,70)");
  nb_s1ap_perdida(7);                       ES("");
  CIERTO(!nb_s1ap_del_mme(7, 70));          ES("");
  CIERTO(nb_s1ap_cerrar(7, nullptr));
  nb_s1ap_perdida(6);                       ES("");
  CIERTO(!nb_s1ap_del_mme(6, 60));          ES("pide(6,60)");
  CIERTO(!nb_s1ap_del_mme(6, 60));          ES("");
  CIERTO(nb_s1ap_del_rrc(6));               // para contestar a la orden de liberar

  // Reset de una y de todas
  en_servicio();
  for (uint32_t e = 1; e <= 4; e++) { nb_s1ap_abrir(e); nb_s1ap_del_mme(e, e); }
  nb_s1ap_soltar(2);                        ES("suelta(2)");
  nb_s1ap_soltar(2);                        ES("");
  nb_s1ap_soltar_todas();                   ES("suelta(1) suelta(3) suelta(4)");
  CIERTO(nb_s1ap_en_servicio());

  // Tabla llena: solo cede el sitio quien ya se fue
  en_servicio();
  for (uint32_t e = 1; e <= NB_S1AP_MAX_CONEXIONES; e++) CIERTO(nb_s1ap_abrir(e));
  CIERTO(!nb_s1ap_abrir(1000));
  nb_s1ap_perdida(9); nb_s1ap_perdida(4);
  CIERTO(nb_s1ap_abrir(1000) && !nb_s1ap_cerrar(4, nullptr) && nb_s1ap_cerrar(9, nullptr));

  // Petición de información ESM: con IMSI, con GUTI y detrás de otro opcional; ni el tipo de mensaje ni nada más cambia
  struct { const char *nas; int en; } esm[] = {
    {"0741710809990700000000010" "2e0e0" "0005" "0201d011d1", 23}, {"0741710bf699f90780005ac0000001" "02e0e0" "0005" "0201d011d1", 26},
    {"07417108099907000000000102e0e0" "000a" "0201d0112803616263d1", 28}, {"07417108099907000000000102e0e0" "0006" "0201d011c1d1", 23}};
  for (auto &e : esm) {
    auto v = hexa(e.nas), antes = v;
    if (nb_s1ap_sin_info_esm(v.data(), (uint32_t)v.size()) != 1) { printf("no se cambió %s\n", e.nas); fallos++; continue; }
    int distintos = 0, donde = -1;
    for (size_t k = 0; k < v.size(); k++) if (v[k] != antes[k]) { distintos++; donde = (int)k; }
    CIERTO(distintos == 1 && antes[donde] == 0xD1 && v[donde] == 0xD0);
    CIERTO(nb_s1ap_sin_info_esm(v.data(), (uint32_t)v.size()) == 0);
  }
  for (const char *x : {"0741710809990700000000010" "2e0e0" "0005" "0201d011d0", "17aabbccdd000741710809990700000000010" "2e0e0" "0005" "0201d011d1",
                        "07417108099907000000001002e0e000050201d011", "0748d1d1d1d1d1d1d1d1d1d1", ""}) {
    auto v = hexa(x), antes = v;
    CIERTO(nb_s1ap_sin_info_esm(v.data(), (uint32_t)v.size()) == 0 && v == antes);
  }

  // Al azar: sucesos en cualquier orden y NAS estropeados. Los sanitizadores miran los accesos; aquí, que nadie se suelte dos veces
  std::mt19937 az(1);
  en_servicio();
  uint32_t id = 1; int64_t t = 0; std::map<uint32_t, int> abiertas;
  for (int k = 0; k < 400000; k++) {
    const uint32_t e = id - az() % 40;
    t += az() % 50; reloj = t;
    switch (az() % 14) {
      case 0: if (az() % 60 == 0) nb_s1ap_caido(t); break;
      case 1: nb_s1ap_asociado(az() % 4, t); break;
      case 2: nb_s1ap_setup(az() % 3 > 0, (int)(az() % 3000), t); break;
      case 3: nb_s1ap_perdida(e); break;
      case 4: nb_s1ap_soltar(e); break;
      case 5: if (az() % 90 == 0) nb_s1ap_soltar_todas(); break;
      case 6: nb_s1ap_cerrar(e, nullptr); break;
      case 7: case 8: nb_s1ap_del_mme(e, e + az() % 2); break;
      case 9: nadie = az() % 2; nb_s1ap_reloj(t); break;
      default: if (const auto *n = nb_s1ap_abrir(id)) { if (abiertas[id]++) fallos++; if (n->enb != id) fallos++; } id++;
    }
    hecho.clear();
  }
  nadie = false; reloj = t += 60000;                // y siempre se puede volver a dar servicio
  if (!nb_s1ap_en_servicio()) { nb_s1ap_caido(t); nb_s1ap_reloj(t + 5000); nb_s1ap_asociado(2, t + 5000); nb_s1ap_setup(1, 0, t + 5000); }
  CIERTO(nb_s1ap_en_servicio());
  for (int k = 0; k < 300000; k++) {
    auto v = hexa(esm[az() % 4].nas);
    for (int j = az() % 4; j > 0; j--) v[az() % v.size()] = (uint8_t)az();
    v.resize(az() % 3 ? v.size() : az() % (v.size() + 1)); v.shrink_to_fit();
    nb_s1ap_sin_info_esm(v.data(), (uint32_t)v.size());
  }
  printf("S1AP: %d comprobaciones, %d fallos\n", vistos, fallos);
  return fallos != 0;
}
