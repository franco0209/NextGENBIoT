// Narrowcast-NB: assemble only contiguous, timestamped sc16 samples.
// Modificado para nextGeNBIot (2026-12): E6c, seguir tras un RX OVERFLOW en vez de apagar el eNB (docs/radio.md).
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <time.h>
#include <vector>

namespace oai {

struct reloj_real {
    static double ahora() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
    static void dormir(double s) {
        if (s <= 0) return;
        struct timespec t; t.tv_sec = (time_t)s; t.tv_nsec = (long)((s - t.tv_sec) * 1e9);
        nanosleep(&t, NULL);
    }
};

// Lee bloques de muestras seguidas del X300 y mantiene su propia cuenta del tiempo: cada bloque empieza exactamente donde
// acabó el anterior. Si faltan muestras (RX OVERFLOW, paquetes perdidos), entrega ceros en su lugar, al ritmo al que
// habrían llegado, y sigue en cuanto vuelven. UHD reanuda por su cuenta: el X300 con UHD 4.10, 50 ms después de avisar.
// Para el eNB es una subida sin señal durante el hueco; la bajada no se interrumpe.
template<class Stream, class Metadata, class Reloj = reloj_real>
class lector_x300 {
public:
    struct bloque { int muestras; int64_t primera; const char *error; };

    explicit lector_x300(double tasa = 0) { iniciar(tasa); }
    void iniciar(double tasa) {
        tasa_ = tasa; esperado_ = -1; en_hueco_ = false; pend_.clear(); pend_n_ = pend_i_ = 0; pend_tick_ = 0;
        adelanto_ = -1e18; desbordes_ = 0; perdidas_ = 0; hueco_ = 0; ultimo_hueco_ = 0;
    }
    int desbordes() const { return desbordes_; }            // avisos de RX OVERFLOW
    int64_t perdidas() const { return perdidas_; }          // muestras sustituidas por ceros, en total
    // Muestras del hueco que acaba de cerrarse en el último bloque (0 si no se cerró ninguno)
    int64_t hueco_cerrado() const { return ultimo_hueco_; }

    bloque leer(Stream &stream, Metadata &md, void **buffers, int canales, int n) {
        ultimo_hueco_ = 0;
        if (n <= 0 || canales <= 0 || tasa_ <= 0) return falla(0, "invalid RX configuration");
        if (esperado_ >= 0) adelanto_ -= 5e-5 * n / tasa_;   // deriva entre relojes: hasta 50 ppm
        int p = 0, vueltas = 0;
        while (p < n) {
            if (++vueltas > 100) return falla(p, "RX sin avance");
            if (pend_n_ > pend_i_) {                         // muestras ya leídas, posteriores a un hueco
                const int64_t falta = pend_tick_ + pend_i_ - (esperado_ + p);
                if (falta > 0) { const int k = (int)std::min<int64_t>(falta, n - p); ceros(buffers, canales, p, k); p += k; continue; }
                const int k = std::min(n - p, pend_n_ - pend_i_);
                for (int c = 0; c < canales; ++c)
                    std::memcpy(destino(buffers, c, p), &pend_[(size_t)c * cap_ + pend_i_], (size_t)k * 4);
                pend_i_ += k; p += k;
                cerrar_hueco();
                continue;
            }
            if (!en_hueco_) {                                // lo normal: directo al destino
                const int got = recibir(stream, md, buffers, canales, p, n - p, 0.1);
                if (md.error_code == Metadata::ERROR_CODE_OVERFLOW) { abrir_hueco(); continue; }
                if (md.error_code != Metadata::ERROR_CODE_NONE) return falla(p, "UHD RX error");
                if (got <= 0 || got > n - p) return falla(p, "invalid RX length");
                if (!md.has_time_spec) return falla(p + got, "missing timestamp");
                const int64_t tick = md.time_spec.to_ticks(tasa_);
                if (esperado_ < 0) esperado_ = tick - p;
                const int64_t salto = tick - (esperado_ + p);
                // ±1: al reanudar, la época del equipo puede caer entre dos muestras y UHD redondea
                if (salto > 1) { guardar(buffers, canales, p, got, tick); continue; }
                if (salto < -1) return falla(p, "timestamp discontinuity");
                p += got;
                adelanto_ = std::max(adelanto_, (esperado_ + p) / tasa_ - Reloj::ahora());
            } else {                                         // aún no han vuelto: se espera como mucho lo que dura el bloque
                // Se pide menos de un paquete: con más, si el plazo vence a medias, UHD guarda el TIMEOUT y lo devuelve en
                // la llamada siguiente, cuando ya no toca.
                const double fin = (esperado_ + n) / tasa_ - adelanto_;
                cap_ = SONDEO;
                pend_.resize((size_t)canales * SONDEO);
                std::vector<void *> b(canales);
                for (int c = 0; c < canales; ++c) b[c] = &pend_[(size_t)c * SONDEO];
                const int got = recibir(stream, md, b.data(), canales, 0, SONDEO, std::max(0.0, fin - Reloj::ahora()));
                if (md.error_code == Metadata::ERROR_CODE_OVERFLOW) { ++desbordes_; continue; }
                if (md.error_code == Metadata::ERROR_CODE_NONE && got > 0 && got <= SONDEO && md.has_time_spec) {
                    pend_tick_ = md.time_spec.to_ticks(tasa_); pend_n_ = got; pend_i_ = 0;
                    en_hueco_ = false;
                    const int64_t atras = esperado_ + p - pend_tick_;
                    if (atras > 0) pend_i_ = (int)std::min<int64_t>(got, atras);   // ya se entregaron ceros en su lugar
                    if (pend_i_ == got) en_hueco_ = true;
                    continue;
                }
                if (md.error_code != Metadata::ERROR_CODE_TIMEOUT && md.error_code != Metadata::ERROR_CODE_NONE)
                    return falla(p, "UHD RX error");
                if (hueco_ > 2 * tasa_) return falla(p, "RX sin muestras durante 2 s tras un OVERFLOW");
                Reloj::dormir(fin - Reloj::ahora());
                ceros(buffers, canales, p, n - p);
                p = n;
            }
        }
        const bloque r = {n, esperado_, nullptr};
        esperado_ += n;
        return r;
    }

private:
    static const int SONDEO = 256;
    static void *destino(void **b, int c, int p) { return static_cast<char *>(b[c]) + (size_t)p * 4; }   // sc16
    int recibir(Stream &s, Metadata &md, void **b, int canales, int p, int n, double plazo) {
        if (canales == 1) return (int)s.recv(destino(b, 0, p), n, md, plazo);
        std::vector<void *> v(canales);
        for (int c = 0; c < canales; ++c) v[c] = destino(b, c, p);
        return (int)s.recv(v, n, md, plazo);
    }
    void ceros(void **b, int canales, int p, int k) {
        for (int c = 0; c < canales; ++c) std::memset(destino(b, c, p), 0, (size_t)k * 4);
        perdidas_ += k; hueco_ += k;
    }
    void guardar(void **b, int canales, int p, int got, int64_t tick) {
        cap_ = got;
        pend_.resize((size_t)canales * got);
        for (int c = 0; c < canales; ++c) std::memcpy(&pend_[(size_t)c * got], destino(b, c, p), (size_t)got * 4);
        pend_tick_ = tick; pend_n_ = got; pend_i_ = 0;
    }
    void abrir_hueco() { ++desbordes_; en_hueco_ = esperado_ >= 0; }
    void cerrar_hueco() { if (hueco_) { ultimo_hueco_ = hueco_; hueco_ = 0; } }
    bloque falla(int n, const char *que) { const bloque r = {n, esperado_, que}; return r; }

    double tasa_, adelanto_;        // adelanto_: hora del equipo menos hora local, la mayor vista
    int64_t esperado_, pend_tick_, perdidas_, hueco_, ultimo_hueco_;
    bool en_hueco_;
    std::vector<int32_t> pend_;
    int cap_ = 0, pend_n_, pend_i_, desbordes_;
};
}
