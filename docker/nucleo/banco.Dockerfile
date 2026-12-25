# Lo que necesita tools/nucleo-banco.py, que la construye si no está: pycrate (mensajes S1AP y NAS), CryptoMobile (firmas y
# cifrado) y pymongo (para darle a un abonado una segunda red)
FROM python:3.12-slim
RUN apt-get update && apt-get install -y --no-install-recommends gcc libc6-dev git ca-certificates \
    && pip install --no-cache-dir pycrate==0.8.1 cryptography==51.0.1 pymongo==4.20.3 \
         "CryptoMobile @ git+https://github.com/P1sec/CryptoMobile.git@e53b92924ca8f43e8caf45b31aff5785414e3d93" \
    && apt-get purge -y --auto-remove gcc libc6-dev git && rm -rf /var/lib/apt/lists/*
