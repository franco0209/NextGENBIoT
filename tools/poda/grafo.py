# dentro del contenedor: grafo de referencias entre secciones de los objetos enlazados
import subprocess,re,collections,sys,os,json
B='/opt/oai/cmake_targets/lte_build_oai/build/'
os.chdir(B)
tam={}; ref=collections.defaultdict(set); define={}; src={}
objs=subprocess.run("find CMakeFiles -name '*.o'",shell=True,capture_output=True,text=True).stdout.split()
def corre(args): return subprocess.run(args,capture_output=True,text=True,errors='replace').stdout
for i in range(0,len(objs),200):
    lote=objs[i:i+200]; cur=None
    for l in corre(['readelf','-SsrW']+lote).split('\n'):
        if l.startswith('File: '): cur=l[6:].strip(); secs={}; rel=None; continue
        m=re.match(r'\s*\[\s*(\d+)\]\s+(\S+)\s+(\S+)\s+\S+\s+\S+\s+([0-9a-f]+)',l)
        if m: 
            secs[m[1]]=m[2]
            if m[2].startswith(('.text','.data','.rodata','.bss')): tam[(cur,m[2])]=int(m[4],16)
            continue
        m=re.match(r"Relocation section '\.rela(\S+)'",l)
        if m: rel=m[1]; continue
        m=re.match(r'[0-9a-f]{16}\s+[0-9a-f]{16}\s+(R_\S+)\s+[0-9a-f]{16}\s+(\S+)',l)
        if m:
            if rel and rel.startswith(('.text','.data','.rodata')): ref[(cur,rel)].add(m[2])
            continue
        m=re.match(r'\s*\d+:\s+[0-9a-f]+\s+\S+\s+(\w+)\s+(GLOBAL|WEAK|LOCAL)\s+\w+\s+(\S+)\s+(\S+)$',l)
        if m and m[3] not in('UND','ABS') and m[1] in('FUNC','OBJECT','NOTYPE','TLS'):
            s='COM' if m[3]=='COM' else secs.get(m[3])
            if s:
                if m[2]=='LOCAL': define[(cur,m[4])]=(cur,s)
                else: define.setdefault(m[4],(cur,s))
def destino(o,n):
    if n.startswith('.'): return (o,n)
    return define.get((o,n)) or define.get(n)
G={k:[d for d in (destino(k[0],n) for n in v) if d and d!=k] for k,v in ref.items()}
raiz=define['main']; extra=[define[x] for x in ('nb_registrar','rx_ulsch_Gen_NB_IoT') if x in define]
G[('R','R')]=[raiz]+extra; R=('R','R')
# orden y dominadores (Cooper-Harvey-Kennedy)
orden=[]; visto={R}; pila=[(R,iter(G[R]))]
while pila:
    n,it=pila[-1]
    for h in it:
        if h not in visto: visto.add(h); pila.append((h,iter(G.get(h,[])))); break
    else: orden.append(n); pila.pop()
num={n:i for i,n in enumerate(orden)}; pred=collections.defaultdict(list)
for n in orden:
    for h in G.get(n,[]):
        if h in num: pred[h].append(n)
idom={R:R}; cambio=True
while cambio:
    cambio=False
    for n in reversed(orden):
        if n==R: continue
        nuevo=None
        for p in pred[n]:
            if p in idom:
                if nuevo is None: nuevo=p; continue
                a,b=p,nuevo
                while a!=b:
                    while num[a]<num[b]: a=idom[a]
                    while num[b]<num[a]: b=idom[b]
                nuevo=a
        if idom.get(n)!=nuevo: idom[n]=nuevo; cambio=True
peso={n:(tam.get(n,0) if n[1].startswith('.text') else 0) for n in orden}; acum=dict(peso)
for n in orden:
    if n!=R: acum[idom[n]]=acum[idom[n]]+acum[n]
corto=lambda n: os.path.basename(n[0])[:-4]+':'+n[1].replace('.text.','')
tot=acum[R]; print('código vivo',tot//1024,'KB; secciones',len(orden))
hijos=collections.defaultdict(list)
for n in orden:
    if n!=R: hijos[idom[n]].append(n)
def arbol(n,prof):
    for h in sorted(hijos[n],key=lambda x:-acum[x])[:14 if prof<2 else 7]:
        if acum[h]<float(sys.argv[1])*1024: break
        print('  '*prof+f'{acum[h]//1024:5} KB  {corto(h)}')
        if prof<int(sys.argv[2]): arbol(h,prof+1)
arbol(R,0)
json.dump([list(n) for n in orden],open('/s/vivas.json','w'))
