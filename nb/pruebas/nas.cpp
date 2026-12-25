// Comprueba el NAS del módem simulado (nb/sim/ue_nas.hpp) con los vectores publicados de cada pieza. La máquina de estados se
// prueba contra un núcleo de verdad (tools/nucleo.sh).
//   g++ -std=c++20 -O2 -march=haswell -Wall -Wextra nb/pruebas/nas.cpp -o /tmp/nas && /tmp/nas
#include <cstdio>
#include <cstring>
#include "../sim/ue_nas.hpp"

using namespace nb::sim;

static octetos de(const char *s) {
  octetos r;
  for (; *s; s += 2) {
    unsigned x;
    sscanf(s, "%2x", &x);
    r.push_back(uint8_t(x));
  }
  return r;
}
static bloque16 de16(const char *s) {
  bloque16 b;
  std::ranges::copy(de(s), b.begin());
  return b;
}
static int fallos = 0;
template <class T>
static void igual(const char *que, const T &x, const char *esperado) {
  const octetos e = de(esperado);
  if (std::ranges::equal(x, e)) return;
  printf("FALLA %s\n", que);
  fallos++;
}

int main() {
  // FIPS 197 C.1, FIPS 180-2 B.1 y B.2, RFC 4231 caso 2, RFC 4493 (0, 16, 40 y 64 bytes)
  igual("AES-128", aes128(de16("000102030405060708090a0b0c0d0e0f"))(de16("00112233445566778899aabbccddeeff")), "69c4e0d86a7b0430d8cdb78070b4c55a");
  auto texto = [](const char *s) { return octetos(s, s + strlen(s)); };
  igual("SHA-256", sha256(texto("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  igual("SHA-256 de dos bloques", sha256(texto("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq")),
        "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
  igual("HMAC-SHA-256", hmac256(texto("Jefe"), texto("what do ya want for nothing?")), "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843");
  const aes128 k(de16("2b7e151628aed2a6abf7158809cf4f3c"));
  const octetos m = de("6bc1bee22e409f96e93d7e117393172aae2d8a571e03ac9c9eb76fac45af8e5130c81c46a35ce411e5fbc1191a0a52eff69f2445df4f9b17ad2b417be66c3710");
  igual("CMAC vacío", cmac(k, {}), "bb1d6929e95937287fa37d129b756746");
  igual("CMAC de 16", cmac(k, std::span(m).first(16)), "070a16b46b4d4144f79bdd9dd04a287c");
  igual("CMAC de 40", cmac(k, std::span(m).first(40)), "dfa66747de9ae63030ca32611497c827");
  igual("CMAC de 64", cmac(k, m), "51f0bebf7e3b9d92fc49741779363cfe");
  // TS 35.208 4.3, juego 1: AUTN = SQN xor AK, AMF y MAC-A
  const octetos rand = de("23553cbe9637a89d218ae64dae47bf35"), autn = de("55f328b43577b9b94a9ffac354dfafb3");
  const milenage a(de16("465b5ce8b199b49faa5f0a2ee238a6bc"), de16("cd63cb71954a9f4e48a5994e37a02baf"), std::span(rand).first<16>(), std::span(autn).first<16>());
  igual("f1", a.mac, "4a9ffac354dfafb3");
  igual("f2", a.res, "a54211d5e3ba50bf");
  igual("f3", a.ck, "b40ba9a3c58b2a05bbf0d987b21bf8cb");
  igual("f4", a.ik, "f769bcd751044604127672711c6d3441");
  igual("f5", a.sqn, "ff9bb4d0b607");
  // TS 33.401 C.2, juego 2
  if (eia2(de16("d3c5d592327fb11c4035c6680af8c6d1"), 0x398a59b4, 0x1a, 1, de("484583d5afe082ae")) != 0xb93787e6) printf("FALLA EIA2\n"), fallos++;
  // TS 33.401 C.1, juego 1: 253 bits
  octetos cifrado = de("981ba6824c1bfb1ab485472029b71d808ce33e2cc3c0b5fc1f3de8a6dc66b1f0");
  eea2(de16("d3c5d592327fb11c4035c6680af8c6d1"), 0x398a59b4, 0x15, 1, cifrado);
  cifrado.back() &= 0xf8;
  igual("EEA2", cifrado, "e9fed8a63d155304d71df20bf3e82214b20ed7dad2f233dc3c22d7bdeeed8e78");
  // Una red que no conoce la clave no pasa: el módem contesta AUTHENTICATION FAILURE, causa 20
  int errores = 0;
  nas_ue ue("999700000000001", de16("465b5ce8b199b49faa5f0a2ee238a6bc"), de16("cd63cb71954a9f4e48a5994e37a02baf"), true,
            [&](bool e, const std::string &) { errores += e; });
  igual("registro", ue.inicial(false), "07417108999907000000001006e06000000004000402" "01d011f4");
  octetos pide = de("075200");
  pide.insert(pide.end(), rand.begin(), rand.end());
  pide.push_back(16);
  pide.insert(pide.end(), autn.begin(), autn.end());
  octetos falsa = pide;
  falsa.back() ^= 1;
  if (const auto r = ue.recibir(falsa); r.size() != 1 || r[0] != de("075c14") || errores != 1) printf("FALLA red falsa\n"), fallos++;
  if (const auto r = ue.recibir(pide); r.size() != 1 || r[0] != de("075308a54211d5e3ba50bf") || errores != 1) printf("FALLA red buena\n"), fallos++;
  if (const auto r = ue.recibir(pide); !r.empty() || errores != 2) printf("FALLA autenticación repetida\n"), fallos++;
  // Sin firma, un rechazo vale y un registro no (TS 24.301 4.4.4.2)
  if (!ue.recibir(de("0742010000")).empty() || ue.registrado() || errores != 3) printf("FALLA ATTACH ACCEPT sin firma\n"), fallos++;
  if (!ue.recibir(de("0201c1")).empty() || errores != 4) printf("FALLA mensaje de sesión sin firma\n"), fallos++;
  if (!ue.recibir(de("074e09")).empty() || errores != 4) printf("FALLA SERVICE REJECT\n"), fallos++;
  printf(fallos ? "%d fallos\n" : "NAS del módem: bien\n", fallos);
  return fallos != 0;
}
