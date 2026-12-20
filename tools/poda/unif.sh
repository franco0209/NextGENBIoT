# aplica unifdef a los .c y .h de enb/ salvo pruebas y controlador; conserva CRLF y bytes
cd /home/franco/Documents/Proyectos/nextGeNBIot/enb; U=/tmp/claude-1000/s/802906865694/scratchpad
n=0; malos=""
while read -r f; do
  cp "$f" $U/tmp.src; $U/unifdef -B -k -e $(cat $U/unifdef.txt) -o $U/tmp.out $U/tmp.src 2> $U/unif.err; r=$?
  if [ $r = 2 ]; then malos="$malos $f"; cat $U/unif.err | head -2; continue; fi
  if [ $r = 1 ]; then cp $U/tmp.out "$f"; n=$((n+1)); fi
done < <(git ls-files . | grep -E "\.[ch]$" | grep -vE "^(tests|targets/ARCH)/")
echo "cambiados $n; no procesados:$malos"
