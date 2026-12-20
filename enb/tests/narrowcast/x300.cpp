// Lector de recepción del X300 (x300_rx.hpp) con un flujo UHD simulado: muestras seguidas siempre, también tras un
// RX OVERFLOW. Cada muestra simulada vale su marca de tiempo, así que cualquier desorden se ve.
#include "../../targets/ARCH/USRP/USERSPACE/LIB/x300_rx.hpp"
#include <cassert>
#include <cstdio>

static double hora;                                  // reloj simulado, en segundos
struct reloj {
    static double ahora() { return hora; }
    static void dormir(double s) { if (s > 0) hora += s; }
};
struct metadata {
    enum { ERROR_CODE_NONE = 0, ERROR_CODE_TIMEOUT = 1, ERROR_CODE_LATE_COMMAND = 2, ERROR_CODE_OVERFLOW = 8 };
    int error_code;
    bool has_time_spec;
    struct stamp { int64_t tick; int64_t to_ticks(double) { return tick; } } time_spec;
};
static const double TASA = 7680000;
static const int N = 7680;
static const int64_t T0 = 7000000000LL;

struct stream {
    int64_t tick = T0;                               // siguiente muestra del equipo
    int64_t corta_en = -1, reanuda = 0;              // el flujo se corta en esta marca y vuelve en reanuda
    bool avisa = true;                               // avisa con OVERFLOW (falso = las muestras saltan sin aviso)
    int trozo = N, error = 0, desfase = 0, avisos = 1;
    bool marca = true;
    int recv(const std::vector<void *> &dst, int n, metadata &md, double plazo) {
        md.error_code = metadata::ERROR_CODE_NONE; md.has_time_spec = marca;
        if (error) { md.error_code = error; return 0; }
        if (corta_en >= 0 && tick >= corta_en) {
            if (avisa && avisos-- > 0) { md.error_code = metadata::ERROR_CODE_OVERFLOW; return 0; }
            tick = reanuda; corta_en = -1;
        }
        n = std::min(n, trozo);
        if (corta_en >= 0) n = (int)std::min<int64_t>(n, corta_en - tick);
        const double existe = (tick - T0 + n) / TASA;       // cuándo está la última
        if (existe > hora + plazo) { hora += plazo; md.error_code = metadata::ERROR_CODE_TIMEOUT; return 0; }
        hora = std::max(hora, existe);
        for (size_t c = 0; c < dst.size(); ++c)
            for (int i = 0; i < n; ++i) static_cast<int32_t *>(dst[c])[i] = (int32_t)(tick - T0 + i + 1 + 1000000000 * (int)c);
        md.time_spec.tick = tick + desfase;
        tick += n;
        return n;
    }
    int recv(void *dst, int n, metadata &md, double plazo) { return recv(std::vector<void *>(1, dst), n, md, plazo); }
};
typedef oai::lector_x300<stream, metadata, reloj> lector;

// Lee «bloques» bloques y comprueba que cada muestra es la suya, salvo ceros en [de, a). Al final del hueco se admite
// perder hasta 255 muestras buenas (33 µs), lo que se pide para saber si ya han vuelto.
static void seguidas(stream s, int canales, int bloques, int64_t de, int64_t a, int desbordes) {
    static int32_t b0[N + 1], b1[N + 1];
    void *dst[] = {b0, b1};
    metadata md;
    lector l(TASA);
    hora = 0;
    int64_t cerrado = 0;
    for (int b = 0; b < bloques; ++b) {
        b0[N] = b1[N] = 0x5a5a5a5a;
        const double antes = hora;
        const lector::bloque r = l.leer(s, md, dst, canales, N);
        assert(!r.error && r.muestras == N && r.primera == T0 + (int64_t)b * N);
        for (int i = 0; i < N; ++i) {
            const int64_t t = (int64_t)b * N + i;
            const bool hueco = t >= de && t < a;
            for (int c = 0; c < canales; ++c) {
                const int32_t v = static_cast<int32_t *>(dst[c])[i];
                const bool margen = a > de && t >= a && t < a + 256;
                assert(v == (hueco ? 0 : (int32_t)(t + 1 + 1000000000 * c)) || (margen && v == 0));
            }
        }
        assert(b0[N] == 0x5a5a5a5a && b1[N] == 0x5a5a5a5a);
        assert(hora - antes < 0.0021);                       // nunca se queda parado: como mucho recupera un bloque
        assert(hora >= (b + 1) * N / TASA - 0.0011);         // ni entrega el futuro: los ceros van al ritmo real
        cerrado += l.hueco_cerrado();
    }
    assert(l.perdidas() >= a - de && l.perdidas() < a - de + (a > de ? 256 : 1));
    assert(cerrado == l.perdidas() && l.desbordes() == desbordes);
}

static const char *error_de(stream s) {
    static int32_t b[N];
    void *dst[] = {b};
    metadata md;
    lector l(TASA);
    hora = 0;
    for (int i = 0; i < 5000; ++i) { const lector::bloque r = l.leer(s, md, dst, 1, N); if (r.error) return r.error; }
    return nullptr;
}

int main() {
    for (int canales = 1; canales <= 2; ++canales) {
        stream s;
        seguidas(s, canales, 20, 0, 0, 0);
        for (int trozo : {364, 996, 3332, 2800, 7679}) { s.trozo = trozo; seguidas(s, canales, 20, 0, 0, 0); }
        s = stream();
        // RX OVERFLOW con reanudación a los 50 ms, en el borde de un bloque y en medio, y con varios avisos
        for (int64_t corte : {5 * N, 5 * N + 1234, 6 * N - 1})
            for (int64_t hueco : {384000, 384001, 100, 7680, 1})
                for (int avisos : {1, 3}) {
                    stream t; t.corta_en = T0 + corte; t.reanuda = T0 + corte + hueco; t.avisos = avisos;
                    if (hueco == 1) continue;                // un redondeo, no un hueco
                    seguidas(t, canales, 80, corte, corte + hueco, avisos);
                }
        // Paquetes perdidos sin aviso: salto de la marca de tiempo
        stream t; t.corta_en = T0 + 3 * N + 728; t.reanuda = t.corta_en + 364; t.avisa = false;
        seguidas(t, canales, 20, 3 * N + 728, 3 * N + 728 + 364, 0);
    }
    stream s;
    s.error = metadata::ERROR_CODE_TIMEOUT; assert(error_de(s));          // sin muestras y sin aviso: fallo, como antes
    s.error = metadata::ERROR_CODE_LATE_COMMAND; assert(error_de(s));
    s = stream(); s.marca = false; assert(error_de(s));
    s = stream(); s.corta_en = T0 + 4 * N; s.reanuda = T0 + 400000000000LL; assert(error_de(s));   // no vuelve nunca
    puts("x300 PASS");
}
