# cincel

Compilador de C11 propio, escrito desde cero en C11, que genera código x86-64 para Linux (ABI System V), compila programas reales sin parches con las cabeceras y la libc del sistema y se compila a sí mismo. Sus cifras salen solo de material de terceros con versión fijada: c-testsuite, la suite torture de GCC, la suite de *Writing a C Compiler*, prueba diferencial con Csmith y YARPGen, las suites de SQLite, Lua, zlib y cinco proyectos más, punto fijo de auto-compilación, compilación doble diversa desde gcc, clang y tcc, y una comparación de rendimiento frente a gcc, clang y tcc en la misma máquina.

Lo que cincel no demuestra está en [LIMITATIONS.md](LIMITATIONS.md). El contrato y las decisiones de diseño están en [vault/CONTRACT.md](vault/CONTRACT.md); las fuentes y versiones fijadas, en [vault/RESEARCH.md](vault/RESEARCH.md).

## Estado

| Fase | Contenido | Estado |
| --- | --- | --- |
| K0 | Fundación: contrato, investigación, plan | cerrada |
| K1 | Compilador de punta a punta (-O0), c-testsuite, writing-a-c-compiler-tests 1–18 | cerrada |
| K2 | Programas reales, torture, auto-compilación, determinismo | cerrada |
| K3 | Optimizador, Csmith y YARPGen, medición y publicación | resultados publicados; no cumple todos sus criterios (ver «Resultados» y [LIMITATIONS.md](LIMITATIONS.md)) |

Versión actual: 1.0.0. Las cifras están en «Resultados», generadas desde `results/`.

## Herramientas externas que usa la cadena

cincel escribe ensamblador AT&T y ejecuta solo estas herramientas del sistema:

- `as` (GNU Binutils) para ensamblar;
- `ld` (GNU Binutils) para enlazar, directamente, sin el driver de gcc;
- la glibc del sistema (cabeceras, `crt1.o`, `crti.o`, `crtn.o`, `libc.so`).

No usa código de LLVM, GCC, QBE, tcc ni de ningún otro compilador.

## Uso

```sh
make                 # construye build/cincel
build/cincel hola.c -o hola
make check           # construye con -Werror y corre las pruebas propias
```

Reproducir las cifras (necesita gcc, clang, tcc, valgrind, tcl, cmake y perf; la red solo se usa en `make fetch`):

```sh
make fetch           # descarga las versiones fijadas a .cache/ y verifica sus huellas
make verify          # corre todas las suites sin red, incluida la medición
make measure         # solo la medición de rendimiento (build/measure/measure.json)
make results         # verify, escribe results/ desde las salidas crudas y regenera la tabla de abajo
make readme          # regenera la tabla de abajo desde results/ sin medir nada
sh scripts/offline.sh  # make verify dentro de `unshare -rn`, sin red
```

## Resultados

Todo lo que sigue sale de `results/measure.json` y `results/suites.json`, que escribe `make results`; la tabla se regenera con `make readme`, y la máquina y las versiones de las herramientas figuran en ella.

<!-- results:begin -->
Generado por `scripts/readme.py` desde `results/suites.json` (`cincel-suites/1`) y `results/measure.json` (`cincel-measure/1`).

### Suites

| Suite | Resultado | Criterio | Cumple |
| --- | --- | --- | --- |
| c-testsuite | 213 de 220 aprobadas, 0 fallas, 7 omitidas | ≥ 213 de 220 aprobadas | sí |
| gcc.c-torture/execute (GCC 16.2.0) | 1692 pruebas: 1360 aprobadas, 110 fallas, 222 omitidas; P/(N−S) = 0.925 | P/(N−S) ≥ 0.90 y S ≤ 300 | sí |
| gcc.c-torture/compile (GCC 16.2.0) | 2003 pruebas: 1607 aprobadas, 396 fallas, 0 muertes; P/N = 0.802 | crash = 0 y P/N ≥ 0.80 | sí |
| writing-a-c-compiler-tests, capítulo 20 | 1135 pruebas, 41 fallas | 0 fallas | no |
| programas `invalid_*` | 692 de 692 rechazados | los 692 rechazados | sí |
| Csmith | 5000 semillas, 0 diferencias, 4103 fallas de cincel, 10 tiempos agotados, 0 fallas de gcc | mismatch = 0 y cincel_crash = 0 | no |
| YARPGen | 2000 semillas, 0 diferencias, 0 fallas de cincel, 0 tiempos agotados, 306 fallas de gcc, 97 demasiado grandes | mismatch = 0 y cincel_crash = 0 | sí |

Los criterios son los de la sección 7 del contrato; las omisiones de c-testsuite y de torture llevan su motivo (ver [LIMITATIONS.md](LIMITATIONS.md)).

### Proyectos reales

| Proyecto | Suite propia compilada por cincel |
| --- | --- |
| sqlite | pasa |
| lua | pasa |
| zlib | pasa |
| bzip2 | pasa |
| libpng | pasa |
| xz | pasa |
| pcre2 | pasa |
| libyaml | pasa |

### Auto-compilación

| Raíz | sha256 de la etapa 2 |
| --- | --- |
| gcc | `9b8fc111261468755e80e1deb3d2a8a834706b83d564a854c63f08253dd95641` |
| clang | `9b8fc111261468755e80e1deb3d2a8a834706b83d564a854c63f08253dd95641` |
| tcc | `9b8fc111261468755e80e1deb3d2a8a834706b83d564a854c63f08253dd95641` |

Punto fijo (etapa 2 = etapa 3 desde las tres raíces): sí. Etapas 2 idénticas entre raíces: sí.

### Rendimiento

Máquina: AMD Ryzen 5 5600G with Radeon Graphics, 14.9 GiB de memoria, Linux 7.3.8-arch1-1.
Herramientas (primera línea de su `--version`):

- cincel: `cincel 1.0.0`
- gcc: `gcc (GCC) 16.2.1 20260810`
- clang: `clang version 23.1.5`
- tcc: `tcc version 0.9.28rc 2026-01-17 makepkg@b39cbc70 (x86_64 Linux)`
- as: `GNU assembler (GNU Binutils) 2.47`
- ld: `GNU ld (GNU Binutils) 2.47`
- glibc: `ldd (GNU libc) 2.44`
- valgrind: `valgrind-3.25.1`
- perf: `perf version 7.3.8-1`

Programas, cargas y compiladores fijos de la sección 8 del contrato; cada corrida comprueba su salida. Se publican mediana, mínimo y máximo.

#### Tiempo de ejecución

Mediana de 5 repeticiones en segundos (mínimo–máximo); una corrida de calentamiento descartada, con `taskset -c 2`.

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 1.692 (1.074–2.602) | 2.266 (1.814–2.651) | 0.874 (0.708–0.942) | 1.840 (1.745–1.908) | 1.433 (0.631–1.692) | 3.199 (2.143–3.350) |
| lua | 4.511 (3.513–4.548) | 4.270 (3.364–4.515) | 2.268 (1.919–2.338) | 2.407 (2.374–2.491) | 0.979 (0.941–1.286) | 2.425 (2.336–3.784) |
| zlib | — | — | — | — | — | 1.332 (1.211–1.476) |
| bzip2 | 1.614 (1.274–2.073) | 1.773 (1.439–2.372) | 1.372 (1.057–2.233) | 4.626 (2.712–5.131) | 2.976 (2.928–3.266) | 4.404 (3.414–5.409) |
| cincel | 5.412 (4.098–6.091) | — | — | 7.172 (6.325–7.358) | 3.412 (3.290–3.760) | 3.808 (2.930–6.082) |

Razón de medianas frente a gcc -O0 (menor es más rápido):

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 0.75 | 1.00 | 0.39 | 0.81 | 0.63 | 1.41 |
| lua | 1.06 | 1.00 | 0.53 | 0.56 | 0.23 | 0.57 |
| zlib | — | — | — | — | — | — |
| bzip2 | 0.91 | 1.00 | 0.77 | 2.61 | 1.68 | 2.48 |
| cincel | — | — | — | — | — | — |
| media geométrica | — | — | — | — | — | — |

Conclusión permitida: la comparación de tiempos de ejecución es *equivalente* (mismo programa fuente, misma entrada, misma máquina; la diferencia es de velocidad real). Ninguna cifra se extrapola a otra máquina.

#### Tiempo de compilación

Mediana de 5 repeticiones en segundos (mínimo–máximo); suma de compilar cada unidad a objeto, sin enlazar.

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 1.528 (1.494–1.644) | 4.801 (3.427–5.919) | 28.652 (25.566–36.557) | 2.460 (2.321–3.353) | 17.006 (15.388–20.028) | 0.217 (0.168–0.286) |
| lua | 1.706 (1.518–1.995) | 4.079 (3.313–4.238) | 12.470 (12.362–12.859) | 1.727 (1.525–2.247) | 3.762 (3.671–4.013) | 0.145 (0.144–0.147) |
| zlib | — | — | — | — | — | 0.157 (0.130–0.178) |
| bzip2 | 0.502 (0.372–0.704) | 0.427 (0.422–0.435) | 4.223 (2.972–5.500) | 0.493 (0.383–0.745) | 4.729 (2.934–5.934) | 0.110 (0.087–0.192) |
| cincel | 1.749 (1.456–2.052) | — | — | 4.148 (3.502–4.468) | 15.054 (13.325–16.109) | 0.345 (0.321–0.366) |

Razón de medianas frente a gcc -O0 (menor es más rápido):

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 0.32 | 1.00 | 5.97 | 0.51 | 3.54 | 0.05 |
| lua | 0.42 | 1.00 | 3.06 | 0.42 | 0.92 | 0.04 |
| zlib | — | — | — | — | — | — |
| bzip2 | 1.18 | 1.00 | 9.89 | 1.15 | 11.08 | 0.26 |
| cincel | — | — | — | — | — | — |
| media geométrica | — | — | — | — | — | — |

Conclusión permitida: la comparación de tiempos de compilación es *comparable*, no equivalente: cincel invoca `as` y tcc no. Ninguna cifra se extrapola a otra máquina.

#### Tamaño del ejecutable

Bytes de una copia tras `strip --strip-all`:

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 1466728 | 1351648 | 1289584 | 1298176 | 1313856 | 1525976 |
| lua | 350688 | 355192 | 277360 | 355208 | 285584 | 384520 |
| zlib | — | — | — | — | — | 170672 |
| bzip2 | 157120 | 136912 | 104056 | 124624 | 116256 | 150640 |
| cincel | 552032 | — | — | 508296 | 426376 | 589440 |

Razón frente a gcc -O0:

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 1.09 | 1.00 | 0.95 | 0.96 | 0.97 | 1.13 |
| lua | 0.99 | 1.00 | 0.78 | 1.00 | 0.80 | 1.08 |
| zlib | — | — | — | — | — | — |
| bzip2 | 1.15 | 1.00 | 0.76 | 0.91 | 0.85 | 1.10 |
| cincel | — | — | — | — | — | — |
| media geométrica | — | — | — | — | — | — |

Conclusión permitida: la comparación de tamaños es *comparable*. Ninguna cifra se extrapola a otra máquina.

#### Memoria del compilador

Memoria residente máxima del árbol de procesos del compilador, en MiB:

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 228.4 | 307.6 | 365.4 | 183.9 | 224.5 | 17.1 |
| lua | 39.8 | 68.6 | 90.9 | 105.4 | 124.1 | 17.3 |
| zlib | — | — | — | — | — | 17.3 |
| bzip2 | 26.6 | 51.1 | 84.4 | 99.1 | 125.0 | 17.3 |
| cincel | 17.3 | — | — | 99.7 | 121.1 | 17.3 |

Razón frente a gcc -O0:

| Programa | cincel -O2 | gcc -O0 | gcc -O2 | clang -O0 | clang -O2 | tcc |
| --- | --- | --- | --- | --- | --- | --- |
| speedtest1 | 0.74 | 1.00 | 1.19 | 0.60 | 0.73 | 0.06 |
| lua | 0.58 | 1.00 | 1.32 | 1.54 | 1.81 | 0.25 |
| zlib | — | — | — | — | — | — |
| bzip2 | 0.52 | 1.00 | 1.65 | 1.94 | 2.45 | 0.34 |
| cincel | — | — | — | — | — | — |
| media geométrica | — | — | — | — | — | — |

Conclusión permitida: la comparación de memoria es *comparable*. Ninguna cifra se extrapola a otra máquina.

#### Instrucciones y ciclos

- Instrucciones (cachegrind, `Ir`) de speedtest1: cincel -O2 14053405821, gcc -O0 18264202161; razón 0.769.
- Ciclos en espacio de usuario (`perf stat -e cycles:u`) de speedtest1: cincel -O2 7791938710, gcc -O0 8480664282; razón 0.919.

Conclusión permitida: la de los tiempos de ejecución (*equivalente*); el conteo de instrucciones es la cifra repetible. Ninguna cifra se extrapola a otra máquina.
<!-- results:end -->

## Listados públicos

cincel deja listo lo necesario para aparecer en los listados públicos de compiladores:

- c-testsuite: el runner está en [`scripts/c-testsuite/cincel`](scripts/c-testsuite/cincel) y el archivo de omisiones, con el motivo de cada una, en [`scripts/c-testsuite/cincel.skip`](scripts/c-testsuite/cincel.skip); ambos están pensados para proponerse en `runners/single-exec/` del repositorio de c-testsuite.
- Compiler Explorer: la solicitud para agregar cincel como compilador.

La propuesta a c-testsuite y la solicitud a Compiler Explorer están pendientes de enviarse.

## Licencia

MIT. Ver [LICENSE](LICENSE).
