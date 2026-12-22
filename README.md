# cincel

Compilador de C11 propio, escrito desde cero en C11, que genera código x86-64 para Linux (ABI System V), compila programas reales sin parches con las cabeceras y la libc del sistema y se compila a sí mismo. Sus cifras salen solo de material de terceros con versión fijada: c-testsuite, la suite torture de GCC, la suite de *Writing a C Compiler*, prueba diferencial con Csmith y YARPGen, las suites de SQLite, Lua, zlib y cinco proyectos más, punto fijo de auto-compilación, compilación doble diversa desde gcc, clang y tcc, y una comparación de rendimiento frente a gcc, clang y tcc en la misma máquina.

Lo que cincel no demuestra está en [LIMITATIONS.md](LIMITATIONS.md). El contrato y las decisiones de diseño están en [vault/CONTRACT.md](vault/CONTRACT.md); las fuentes y versiones fijadas, en [vault/RESEARCH.md](vault/RESEARCH.md).

## Estado

| Fase | Contenido | Estado |
| --- | --- | --- |
| K0 | Fundación: contrato, investigación, plan | cerrada |
| K1 | Compilador de punta a punta (-O0), c-testsuite, writing-a-c-compiler-tests 1–18 | Cerrada |
| K2 | Programas reales, torture, auto-compilación, determinismo | Cerrada |
| K3 | Optimizador, Csmith y YARPGen, medición y publicación | pendiente |

### Resultados de K1

Medidos en la verificación del cierre de K1 (registro en `vault/private/evidence/k1-acceptance.log`); todavía no son las cifras de `results/`, que se publican al cerrar K3:

- pruebas propias (`make check`, con `-pedantic -Wall -Wextra -Werror`): 998 aprobadas, 0 fallas, de 998;
- writing-a-c-compiler-tests, capítulos 1 a 18 con `--extra-credit`: 0 fallas;
- programas `invalid_*`: `INVALID total=692 ok=692`;
- c-testsuite: al menos 213 de 220 aprobadas; las otras siete se omiten con motivo en `scripts/c-testsuite/cincel.skip` (ver [LIMITATIONS.md](LIMITATIONS.md));
- independencia: `ldd` lista solo libc y su cargador, y cincel ejecuta solo `as` y `ld`.

### Resultados de K2

Medidos en la verificación del cierre de K2 (registro en `vault/private/evidence/k2-acceptance.log`); todavía no son las cifras de `results/`, que se publican al cerrar K3:

- pruebas propias (`make check`, con `-pedantic -Wall -Wextra -Werror`): 1109 aprobadas, 0 fallas, de 1109;
- gcc.c-torture/execute (GCC 16.2.0): 1692 pruebas, 1364 aprobadas, 222 omitidas con motivo, 106 fallidas (P/(N-S) = 1364/1470);
- gcc.c-torture/compile: 2003 pruebas, 1607 aprobadas, ninguna con muerte de cincel por señal (P/N = 1607/2003);
- SQLite 3.54.1 compilado por cincel: `testrunner.tcl veryquick`, 0 errores de 331446 pruebas;
- Lua 5.4.9: `all.lua` termina con `final OK !!!`; zlib: `*** zlib 64-bit test OK ***`;
- bzip2, libpng, xz, pcre2 y libyaml: la suite de cada uno pasa;
- auto-compilación: las etapas 2 y 3 son idénticas byte a byte, y las etapas 2 desde gcc, clang y tcc también (sha256 `a56839f7…9777`);
- determinismo: la amalgamación de SQLite con -O2 da el mismo sha256 en dos directorios (`.s` `e938d7f1…`, `.o` `35410647…`);
- sanitizadores: cincel con `-fsanitize=address,undefined` pasa c-testsuite y la suite propia sin reportes.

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
Sin resultados todavía: se publican al cerrar K3.
<!-- results:end -->

## Listados públicos

cincel deja listo lo necesario para aparecer en los listados públicos de compiladores:

- c-testsuite: el runner está en [`scripts/c-testsuite/cincel`](scripts/c-testsuite/cincel) y el archivo de omisiones, con el motivo de cada una, en [`scripts/c-testsuite/cincel.skip`](scripts/c-testsuite/cincel.skip); ambos están pensados para proponerse en `runners/single-exec/` del repositorio de c-testsuite.
- Compiler Explorer: la solicitud para agregar cincel como compilador.

La propuesta a c-testsuite y la solicitud a Compiler Explorer están pendientes de enviarse.

## Licencia

MIT. Ver [LICENSE](LICENSE).
