// nextGeNBIot: NAS del módem simulado, para hablar con un núcleo de verdad (docs/ue-simulado.md): registro con autenticación
// y seguridad, vuelta desde reposo y datos IP dentro del NAS. Escrito desde TS 24.301 (mensajes), 33.401 (claves, EIA2 y EEA2) y
// 35.206 (Milenage). Solo lo que hace un módem NB-IoT con CP-CIoT: un portador, EIA2 y EEA0 o EEA2. Comprueba todo lo que firma
// la red. Contesta a los pings y manda los suyos.
#pragma once
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>
#include <immintrin.h>

namespace nb::sim {

using octetos = std::vector<uint8_t>;
using bloque16 = std::array<uint8_t, 16>;

class aes128 {                                                      // GCC no cuenta AES en -march=haswell: se pide aquí
 public:
  __attribute__((target("aes"))) explicit aes128(const bloque16 &clave) {
    __m128i k = _mm_loadu_si128(reinterpret_cast<const __m128i *>(clave.data()));
    k_[0] = k;
    for (int i = 1, rcon = 1; i <= 10; i++, rcon = rcon & 0x80 ? 0x1b : rcon << 1) {
      // Con las cuatro columnas iguales, AESENCLAST deja en cada una SubWord(RotWord(última)) ^ rcon
      const __m128i t = _mm_aesenclast_si128(_mm_shuffle_epi8(k, _mm_set1_epi32(0x0c0f0e0d)), _mm_set1_epi32(rcon));
      for (int j = 0; j < 3; j++) k = _mm_xor_si128(k, _mm_slli_si128(k_[i - 1], 4 * (j + 1)));
      k_[i] = k = _mm_xor_si128(k, t);
    }
  }
  __attribute__((target("aes"))) bloque16 operator()(const bloque16 &x) const {
    __m128i v = _mm_xor_si128(_mm_loadu_si128(reinterpret_cast<const __m128i *>(x.data())), k_[0]);
    for (int i = 1; i < 10; i++) v = _mm_aesenc_si128(v, k_[i]);
    v = _mm_aesenclast_si128(v, k_[10]);
    bloque16 y;
    _mm_storeu_si128(reinterpret_cast<__m128i *>(y.data()), v);
    return y;
  }

 private:
  __m128i k_[11];
};

inline std::array<uint8_t, 32> sha256(std::span<const uint8_t> m) {
  static constexpr uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01,
      0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc,
      0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
      0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
      0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08,
      0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
      0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  octetos d(m.begin(), m.end());
  d.push_back(0x80);
  while (d.size() % 64 != 56) d.push_back(0);
  for (int i = 7; i >= 0; i--) d.push_back(uint8_t(uint64_t(m.size()) * 8 >> (8 * i)));
  for (size_t p = 0; p < d.size(); p += 64) {
    uint32_t w[64], v[8];
    for (size_t i = 0; i < 16; i++) w[i] = uint32_t(d[p + 4 * i] << 24 | d[p + 4 * i + 1] << 16 | d[p + 4 * i + 2] << 8 | d[p + 4 * i + 3]);
    for (size_t i = 16; i < 64; i++) {
      const uint32_t a = w[i - 15], b = w[i - 2];
      w[i] = w[i - 16] + w[i - 7] + (std::rotr(a, 7) ^ std::rotr(a, 18) ^ a >> 3) + (std::rotr(b, 17) ^ std::rotr(b, 19) ^ b >> 10);
    }
    std::copy_n(h, 8, v);
    for (size_t i = 0; i < 64; i++) {
      const uint32_t t1 = v[7] + (std::rotr(v[4], 6) ^ std::rotr(v[4], 11) ^ std::rotr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
      const uint32_t t2 = (std::rotr(v[0], 2) ^ std::rotr(v[0], 13) ^ std::rotr(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
      std::copy_backward(v, v + 7, v + 8);
      v[4] += t1;
      v[0] = t1 + t2;
    }
    for (size_t i = 0; i < 8; i++) h[i] += v[i];
  }
  std::array<uint8_t, 32> r;
  for (size_t i = 0; i < 32; i++) r[i] = uint8_t(h[i / 4] >> (24 - 8 * (i % 4)));
  return r;
}

// Claves de 32 bytes como mucho: son todas las que hay aquí
inline std::array<uint8_t, 32> hmac256(std::span<const uint8_t> clave, std::span<const uint8_t> m) {
  octetos dentro(64, 0x36), fuera(64, 0x5c);
  for (size_t i = 0; i < clave.size(); i++) dentro[i] ^= clave[i], fuera[i] ^= clave[i];
  dentro.insert(dentro.end(), m.begin(), m.end());
  const auto h = sha256(dentro);
  fuera.insert(fuera.end(), h.begin(), h.end());
  return sha256(fuera);
}

inline bloque16 cmac(const aes128 &e, std::span<const uint8_t> m) {
  auto doble = [](const bloque16 &x) {
    bloque16 y;
    for (size_t i = 0; i < 16; i++) y[i] = uint8_t(x[i] << 1 | (i < 15 ? x[i + 1] >> 7 : 0));
    if (x[0] & 0x80) y[15] ^= 0x87;
    return y;
  };
  bloque16 k = doble(e({})), x{};
  const size_t n = m.empty() ? 1 : (m.size() + 15) / 16;
  const bool justo = !m.empty() && m.size() % 16 == 0;
  if (!justo) k = doble(k);
  for (size_t i = 0; i < 16 * n; i++) {
    x[i % 16] ^= i < m.size() ? m[i] : i == m.size() ? 0x80 : 0;
    if (i >= 16 * (n - 1)) x[i % 16] ^= k[i % 16];
    if (i % 16 == 15) x = e(x);
  }
  return x;
}

// Milenage (TS 35.206), con el SQN sacado del AUTN
struct milenage {
  bloque16 ck{}, ik{};
  std::array<uint8_t, 8> mac{}, res{};
  std::array<uint8_t, 6> sqn{};

  milenage(const bloque16 &k, const bloque16 &opc, std::span<const uint8_t, 16> rand, std::span<const uint8_t, 16> autn) {
    const aes128 e(k);
    bloque16 t, in;
    for (size_t i = 0; i < 16; i++) t[i] = rand[i] ^ opc[i];
    t = e(t);
    auto f = [&](size_t rota, uint8_t c) {                          // OUT2 a OUT5
      bloque16 x;
      for (size_t i = 0; i < 16; i++) x[i] = t[(i + rota) % 16] ^ opc[(i + rota) % 16];
      x[15] ^= c;
      x = e(x);
      for (size_t i = 0; i < 16; i++) x[i] ^= opc[i];
      return x;
    };
    const bloque16 o2 = f(0, 1);
    ck = f(4, 2);
    ik = f(8, 4);
    std::copy_n(o2.begin() + 8, 8, res.begin());
    for (size_t i = 0; i < 6; i++) sqn[i] = autn[i] ^ o2[i];
    for (size_t i = 0; i < 16; i++) in[i] = i % 8 < 6 ? sqn[i % 8] : autn[i % 8];
    for (size_t i = 0; i < 16; i++) t[i] ^= in[(i + 8) % 16] ^ opc[(i + 8) % 16];
    t = e(t);
    for (size_t i = 0; i < 8; i++) mac[i] = t[i] ^ opc[i];
  }
};

// EIA2 (TS 33.401 B.2.3). sentido: 0, subida; 1, bajada
inline uint32_t eia2(const bloque16 &clave, uint32_t cuenta, int portador, int sentido, std::span<const uint8_t> m) {
  octetos x = {uint8_t(cuenta >> 24), uint8_t(cuenta >> 16), uint8_t(cuenta >> 8), uint8_t(cuenta), uint8_t(portador << 3 | sentido << 2), 0, 0, 0};
  x.insert(x.end(), m.begin(), m.end());
  const bloque16 t = cmac(aes128(clave), x);
  return uint32_t(t[0] << 24 | t[1] << 16 | t[2] << 8 | t[3]);
}

// EEA2 (TS 33.401 B.1.3), en su sitio
inline void eea2(const bloque16 &clave, uint32_t cuenta, int portador, int sentido, std::span<uint8_t> m) {
  const aes128 e(clave);
  bloque16 t = {uint8_t(cuenta >> 24), uint8_t(cuenta >> 16), uint8_t(cuenta >> 8), uint8_t(cuenta), uint8_t(portador << 3 | sentido << 2)};
  for (size_t i = 0; i < m.size(); i++) {
    t[14] = uint8_t(i >> 12);
    t[15] = uint8_t(i >> 4);
    m[i] ^= e(t)[i % 16];
  }
}

// El módem: recibir() devuelve lo que hay que contestar a cada mensaje de la red
class nas_ue {
 public:
  using aviso = std::function<void(bool error, const std::string &)>;

  // cp: desde reposo entra con CONTROL PLANE SERVICE REQUEST, como manda la norma con CP-CIoT; si no, con SERVICE REQUEST
  nas_ue(std::string imsi, const bloque16 &k, const bloque16 &opc, bool cp, aviso di)
      : imsi_(std::move(imsi)), k_(k), opc_(opc), cp_(cp), di_(std::move(di)) {}

  // Con cada paquete dice si espera más (Release assistance indication): tras su ping, la respuesta; tras contestar a otro, nada
  void indicar_fin(bool si) { indica_ = si; }

  bool registrado() const { return registrado_; }
  uint32_t ip() const { return ip_; }
  uint16_t mmegi() const { return mmegi_; }
  uint8_t mmec() const { return mmec_; }
  uint32_t m_tmsi() const { return m_tmsi_; }
  int ue_id() const { return int(std::stoull(imsi_) % 4096); }      // TS 36.304 7.1

  // El primer mensaje de una conexión: petición de registro o, ya registrado, la vuelta desde reposo; con CP-CIoT puede llevar ya
  // un paquete IP, y entonces va cifrado solo él (TS 24.301 4.4.5)
  octetos inicial(bool por_aviso, const octetos &ip = {}) {
    firmada_ = false;
    pide_ = registrado_;
    if (registrado_) {
      if (cp_) {
        octetos m = {0x07, 0x4d, uint8_t(ksi_ << 4 | por_aviso)};
        if (ip.empty()) return proteger(1, m);
        const octetos d = datos(ip, 2);
        m.insert(m.end(), {0x78, uint8_t(d.size() >> 8), uint8_t(d.size())});
        m.insert(m.end(), d.begin(), d.end());
        return proteger(5, m);
      }
      octetos m = {0xc7, uint8_t(ksi_ << 5 | (ul_ & 31))};          // 8.2.25: con la cuenta y la firma recortadas
      const uint32_t c = eia2(k_int_, ul_++, 0, 0, m);
      m.push_back(uint8_t(c >> 8));
      m.push_back(uint8_t(c));
      return m;
    }
    segura_ = false;
    octetos m = {0x07, 0x41, 0x71, 8, uint8_t((imsi_[0] - '0') << 4 | 9)};   // registro EPS, sin clave; IMSI de 15 cifras
    for (size_t i = 1; i < 15; i += 2) m.push_back(uint8_t((imsi_[i + 1] - '0') << 4 | (imsi_[i] - '0')));
    m.push_back(uint8_t(CAPACIDAD.size()));
    m.insert(m.end(), CAPACIDAD.begin(), CAPACIDAD.end());
    const octetos pdn = {0x02, 0x01, 0xd0, 0x11};                   // PDN CONNECTIVITY REQUEST: IPv4, petición inicial
    m.insert(m.end(), {0, uint8_t(pdn.size())});
    m.insert(m.end(), pdn.begin(), pdn.end());
    m.push_back(0xf4);                                              // Additional update type: CP-CIoT (9.9.3.0B)
    return m;
  }

  // Un ping suyo a la puerta de enlace, de n bytes con la cabecera IP
  octetos ping(size_t n) {
    octetos p(std::max<size_t>(n, 28));
    const uint32_t a = (ip_ & 0xffff0000) | 1;
    const uint8_t cab[] = {0x45, 0, uint8_t(p.size() >> 8), uint8_t(p.size()), 0, 0, 0, 0, 64, 1, 0, 0, uint8_t(ip_ >> 24), uint8_t(ip_ >> 16),
                           uint8_t(ip_ >> 8), uint8_t(ip_), uint8_t(a >> 24), uint8_t(a >> 16), uint8_t(a >> 8), uint8_t(a), 8, 0, 0, 0,
                           0x4e, 0x42, uint8_t(pings_ >> 8), uint8_t(pings_)};
    pings_++;
    std::ranges::copy(cab, p.begin());
    for (size_t i = 28; i < p.size(); i++) p[i] = uint8_t(i * 7 + pings_);
    for (const auto &[desde, hasta, en] : {std::tuple<size_t, size_t, size_t>{0, 20, 10}, {20, p.size(), 22}}) {
      const uint16_t s = suma(std::span(p).subspan(desde, hasta - desde));
      p[en] = uint8_t(s >> 8);
      p[en + 1] = uint8_t(s);
    }
    return ping_ = p;
  }

  std::vector<octetos> recibir(octetos m) {
    if (m.size() < 3) return falla("mensaje NAS corto");
    const int cabecera = m[0] >> 4;
    std::span<const uint8_t> p = m;
    if ((m[0] & 15) == 7 && cabecera) {
      if (m.size() < 8) return falla("mensaje NAS protegido corto");
      p = p.subspan(6);
      if (cabecera == 3) {                                          // SECURITY MODE COMMAND: contexto nuevo
        if (p[1] != 0x5d) return falla("contexto nuevo en un mensaje que no es SECURITY MODE COMMAND");
        if (p[2] != 0x02 && p[2] != 0x22) return falla("algoritmos de seguridad no pedidos: " + hexa(p[2]));
        cifra_ = p[2] >> 4;
        k_enc_ = derivar(k_asme_, 1, 2);
        k_int_ = derivar(k_asme_, 2, 2);
        ul_ = dl_ = 0;
      } else if (cabecera != 2 || !segura_) {
        return falla("cabecera de seguridad inesperada: " + hexa(m[0]));
      }
      uint32_t cuenta = (dl_ & ~255u) | m[5];
      if (cuenta < dl_) cuenta += 256;
      if (eia2(k_int_, cuenta, 0, 1, std::span(m).subspan(5)) != uint32_t(m[1] << 24 | m[2] << 16 | m[3] << 8 | m[4]))
        return falla("la firma de la red no es buena");
      if (cuenta != dl_) di_(false, "faltan " + std::to_string(cuenta - dl_) + " mensajes NAS de la red");
      dl_ = cuenta + 1;
      firmada_ = true;
      if (cifra_ && cabecera == 2) eea2(k_enc_, cuenta, 0, 1, std::span(m).subspan(6));
    } else if (firmada_ || (p[0] & 15) == 2 || !vale_sin_firma(p[1])) {
      return falla("mensaje NAS sin firma: " + hexa(p[1]));
    }
    if (p.size() < 3 && p[1] != 0x4f && p[1] != 0x46) return falla("mensaje NAS corto: " + hexa(p[1]));
    if ((p[0] & 15) == 2) return sesion(p);
    switch (p[1]) {
      case 0x42: return aceptado(p);
      case 0x44: case 0x4e:                                         // ATTACH REJECT y SERVICE REJECT
        registrado_ = segura_ = false;
        if (p[1] == 0x4e && p[2] == 9) { di_(false, "servicio rechazado, la red no lo reconoce: tiene que registrarse otra vez"); return {}; }
        return falla(std::string(p[1] == 0x44 ? "registro" : "servicio") + " rechazado, causa " + std::to_string(p[2]));
      case 0x4f:
        if (!std::exchange(pide_, false)) return falla("SERVICE ACCEPT sin haberlo pedido, o después de los datos");
        di_(false, "SERVICE ACCEPT");
        return {};
      case 0x52: return autenticar(p);
      case 0x55: {                                                  // IDENTITY REQUEST: IMSI o IMEISV
        octetos r = {0x07, 0x56, 8, uint8_t((imsi_[0] - '0') << 4 | 9)};
        if ((p[2] & 7) == 1) for (size_t i = 1; i < 15; i += 2) r.push_back(uint8_t((imsi_[i + 1] - '0') << 4 | (imsi_[i] - '0')));
        else { r.pop_back(); r.back() = 9; r.insert(r.end(), IMEISV.begin(), IMEISV.end()); }
        return {segura_ ? proteger(2, r) : r};
      }
      case 0x5d: return modo_seguro(p);
      case 0x61: return {};                                         // EMM INFORMATION
      case 0x45:                                                    // DETACH REQUEST de la red
        registrado_ = false;
        di_(false, "la red da de baja al módem");
        return {proteger(2, {0x07, 0x46})};
      default: return falla("mensaje EMM sin atender: " + hexa(p[1]));
    }
  }

 private:
  // 9.9.3.34: EEA0 a EEA2, EIA1 y EIA2, y CP-CIoT
  static constexpr std::array<uint8_t, 6> CAPACIDAD = {0xe0, 0x60, 0, 0, 0, 0x04};
  static constexpr std::array<uint8_t, 9> IMEISV = {0x33, 0x15, 0x32, 0x54, 0x76, 0x98, 0x10, 0x32, 0xf4};

  // Lo que vale sin firma mientras la red no haya firmado nada en esta conexión (TS 24.301 4.4.4.2)
  static bool vale_sin_firma(uint8_t tipo) {
    return tipo == 0x44 || tipo == 0x46 || tipo == 0x4b || tipo == 0x4e || tipo == 0x52 || tipo == 0x54 || tipo == 0x55;
  }

  static std::string hexa(uint8_t x) {
    static const char d[] = "0123456789abcdef";
    return {d[x >> 4], d[x & 15]};
  }
  std::vector<octetos> falla(const std::string &m) { di_(true, "NAS: " + m); return {}; }

  // K_NASint y K_NASenc (TS 33.401 A.7)
  static bloque16 derivar(const std::array<uint8_t, 32> &k_asme, uint8_t para, uint8_t algoritmo) {
    const auto h = hmac256(k_asme, octetos{0x15, para, 0, 1, algoritmo, 0, 1});
    bloque16 r;
    std::copy_n(h.begin() + 16, 16, r.begin());
    return r;
  }

  // Cabeceras: 1, solo firma; 2 y 4, además cifrado; 5, cifrado solo el valor del contenedor
  octetos proteger(int cabecera, const octetos &m) {
    octetos r(6 + m.size());
    r[0] = uint8_t(cabecera << 4 | 7);
    r[5] = uint8_t(ul_);
    std::ranges::copy(m, r.begin() + 6);
    if (cifra_ && cabecera != 1) eea2(k_enc_, ul_, 0, 0, std::span(r).subspan(cabecera == 5 ? 12 : 6));
    const uint32_t c = eia2(k_int_, ul_++, 0, 0, std::span(r).subspan(5));
    for (size_t i = 0; i < 4; i++) r[1 + i] = uint8_t(c >> (24 - 8 * i));
    return r;
  }

  std::vector<octetos> autenticar(std::span<const uint8_t> p) {
    if (p.size() < 36 || p[19] != 16) return falla("AUTHENTICATION REQUEST mal formado");
    const auto rand = p.subspan<3, 16>(), autn = p.subspan<20, 16>();
    const milenage a(k_, opc_, rand, autn);
    if (!std::equal(a.mac.begin(), a.mac.end(), autn.begin() + 8)) {
      falla("la red no demuestra que conoce la clave del abonado");
      return {{0x07, 0x5c, 20}};
    }
    if (a.sqn <= sqn_) return falla("autenticación repetida");
    sqn_ = a.sqn;
    ksi_ = p[2] & 7;
    octetos clave(a.ck.begin(), a.ck.end());                        // K_ASME (TS 33.401 A.2), con la red 999/70
    clave.insert(clave.end(), a.ik.begin(), a.ik.end());
    octetos s = {0x10, 0x99, 0xf9, 0x07, 0, 3};
    s.insert(s.end(), autn.begin(), autn.begin() + 6);
    s.insert(s.end(), {0, 6});
    k_asme_ = hmac256(clave, s);
    octetos r = {0x07, 0x53, 8};
    r.insert(r.end(), a.res.begin(), a.res.end());
    return {r};
  }

  std::vector<octetos> modo_seguro(std::span<const uint8_t> p) {
    const size_t n = p.size() > 4 ? p[4] : 0;
    if (p.size() < 5 + n || n < 2 || !std::equal(p.begin() + 5, p.begin() + 5 + long(n), CAPACIDAD.begin()))
      return falla("la red repite otras capacidades de seguridad");
    segura_ = true;
    octetos r = {0x07, 0x5e};
    if (std::ranges::any_of(p.subspan(5 + n), [](uint8_t x) { return x == 0xc1; })) {   // pide el IMEISV
      r.insert(r.end(), {0x23, 9});
      r.insert(r.end(), IMEISV.begin(), IMEISV.end());
    }
    return {proteger(4, r)};
  }

  std::vector<octetos> aceptado(std::span<const uint8_t> p) {       // ATTACH ACCEPT (8.2.1)
    size_t i = 4;                                                   // resultado y T3412
    if (i >= p.size()) return falla("ATTACH ACCEPT corto");
    i += 1 + size_t(p[i]);                                          // lista de zonas
    if (i + 2 > p.size()) return falla("ATTACH ACCEPT corto");
    const size_t n = size_t(p[i] << 8 | p[i + 1]);
    i += 2;
    if (i + n > p.size() || n < 3 || p[i + 2] != 0xc1) return falla("ATTACH ACCEPT sin portador");
    const auto e = p.subspan(i, n);                                 // ACTIVATE DEFAULT EPS BEARER CONTEXT REQUEST
    i += n;
    size_t j = 3;                                                   // calidad, APN y dirección, los tres con su largo
    for (int k = 0; k < 2 && j < n; k++) j += 1 + size_t(e[j]);
    if (j + 6 > n || e[j] < 5 || (e[j + 1] & 7) != 1) return falla("ATTACH ACCEPT sin dirección IPv4");
    ip_ = uint32_t(e[j + 2] << 24 | e[j + 3] << 16 | e[j + 4] << 8 | e[j + 5]);
    if (i + 13 > p.size() || p[i] != 0x50 || p[i + 1] != 11) return falla("ATTACH ACCEPT sin GUTI");
    mmegi_ = uint16_t(p[i + 6] << 8 | p[i + 7]);
    mmec_ = p[i + 8];
    m_tmsi_ = uint32_t(p[i + 9] << 24 | p[i + 10] << 16 | p[i + 11] << 8 | p[i + 12]);
    registrado_ = true;
    ebi_ = e[0] >> 4;
    di_(false, "REGISTRADO");
    return {proteger(2, {0x07, 0x43, 0, 3, e[0], 0, 0xc2})};        // ATTACH COMPLETE con ACTIVATE DEFAULT... ACCEPT
  }

  octetos datos(const octetos &ip, uint8_t fin) const {             // ESM DATA TRANSPORT (8.3.25)
    octetos r(5 + ip.size() + indica_, uint8_t(0xf0 | fin));
    std::ranges::copy(octetos{uint8_t(ebi_ << 4 | 2), 0, 0xeb, uint8_t(ip.size() >> 8), uint8_t(ip.size())}, r.begin());
    std::ranges::copy(ip, r.begin() + 5);
    return r;
  }

  static uint16_t suma(std::span<const uint8_t> p) {                // RFC 1071
    uint32_t s = 0;
    for (size_t i = 0; i < p.size(); i++) s += uint32_t(p[i]) << (i % 2 ? 0 : 8);
    while (s >> 16) s = (s & 0xffff) + (s >> 16);
    return uint16_t(~s);
  }

  // Un paquete IP para el módem: si es un ping, devuelve la respuesta
  octetos paquete(std::span<const uint8_t> p) {
    const size_t c = p.empty() ? 0 : 4 * size_t(p[0] & 15);
    if (c < 20 || p.size() < c + 8 || p[0] >> 4 != 4 || size_t(p[2] << 8 | p[3]) != p.size() || suma(p.first(c)))
      return falla("lo que hay en ESM DATA TRANSPORT no es un paquete IPv4"), octetos{};
    if (uint32_t(p[16] << 24 | p[17] << 16 | p[18] << 8 | p[19]) != ip_) return falla("paquete IP para otro"), octetos{};
    const std::string largo = std::to_string(p.size()) + " bytes";
    if (p[9] != 1 || (p[c] != 8 && p[c] != 0)) return di_(false, "paquete IP de " + largo), octetos{};
    if (suma(p.subspan(c))) return falla("ping estropeado"), octetos{};
    if (p[c] == 0) {                                                // la respuesta al suyo
      if (ping_.size() != p.size() || !std::equal(p.begin() + 24, p.end(), ping_.begin() + 24)) falla("la respuesta al ping no es la suya");
      else di_(false, "vuelve su ping de " + largo);
      return {};
    }
    di_(false, "ping de " + largo);
    octetos r(p.begin(), p.end());
    std::swap_ranges(r.begin() + 12, r.begin() + 16, r.begin() + 16);
    r[c] = r[c + 2] = r[c + 3] = 0;
    const uint16_t s = suma(std::span(r).subspan(c));
    r[c + 2] = uint8_t(s >> 8);
    r[c + 3] = uint8_t(s);
    return r;
  }

  std::vector<octetos> sesion(std::span<const uint8_t> p) {
    pide_ = false;                                                  // un mensaje de sesión también acepta el servicio (5.6.1.4.2)
    if (p[2] == 0xeb) {
      if (p.size() < 5 || p.size() < size_t(5 + (p[3] << 8 | p[4])) || p[0] >> 4 != ebi_) return falla("ESM DATA TRANSPORT mal formado");
      const octetos r = paquete(p.subspan(5, size_t(p[3] << 8 | p[4])));
      return r.empty() ? std::vector<octetos>{} : std::vector<octetos>{proteger(2, datos(r, 1))};
    }
    if (p[2] != 0xd9) return falla("mensaje ESM sin atender: " + hexa(p[2]));
    octetos r = {0x02, p[1], 0xda, 0x28, 9, 8};                     // ESM INFORMATION RESPONSE con el APN
    for (char c : {'i', 'n', 't', 'e', 'r', 'n', 'e', 't'}) r.push_back(uint8_t(c));
    return {segura_ ? proteger(2, r) : r};
  }

  std::string imsi_;
  bloque16 k_, opc_, k_int_{}, k_enc_{};
  bool cp_, indica_ = false;
  aviso di_;
  std::array<uint8_t, 32> k_asme_{};
  std::array<uint8_t, 6> sqn_{};
  bool registrado_ = false, segura_ = false;
  bool firmada_ = false;                                            // la red ya ha firmado algo en esta conexión
  bool cifra_ = false;                                              // EEA2; si no, EEA0
  bool pide_ = false;                                               // ha pedido servicio y la red no ha contestado
  int ksi_ = 7, ebi_ = 5, pings_ = 0;
  octetos ping_;                                                    // el último suyo
  uint32_t ul_ = 0, dl_ = 0;                                        // cuentas NAS: la siguiente que se manda y la que se espera
  uint32_t ip_ = 0, m_tmsi_ = 0;
  uint16_t mmegi_ = 0;
  uint8_t mmec_ = 0;
};

}  // namespace nb::sim
