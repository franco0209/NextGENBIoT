# dentro del contenedor: sincroniza y compila; $1=conf para reconfigurar
set -e
cd /n/enb && find . -type f ! -name CMakeLists.txt | while read -r f; do cmp -s "$f" "/opt/oai/$f" || { mkdir -p "$(dirname "/opt/oai/$f")"; cp "$f" "/opt/oai/$f"; }; done
cd /opt/oai && find . -type f ! -path './cmake_targets/lte_build_oai/*' ! -name exportados.txt | while read -r f; do [ -e "/n/enb/$f" ] || rm -f "$f"; done
cp -r /n/nb/. /opt/nb/
cd cmake_targets/lte_build_oai/build
if [ "$1" = conf ]; then
  cp /n/enb/CMakeLists.txt /n/enb/exportados.txt /opt/oai/
  cmake -DCMAKE_BUILD_TYPE=RelWithDebInfo -DNB_C_EXTRA="-fcommon -Werror=implicit-function-declaration -Werror=int-conversion" -DNB_CXX_STD=c++17 /opt/oai > /s/poda-cmake.log 2>&1
fi
make -j4 lte-softmodem > /s/poda-make.log 2>&1 || { grep -E "error|undefined" /s/poda-make.log | head -${2:-25}; exit 1; }
python3 /n/tools/poda/vivas.py $PWD /opt/oai /s/vivas_f.json
