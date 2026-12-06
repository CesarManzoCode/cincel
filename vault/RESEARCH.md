# Investigación de cincel

Fuentes primarias con su revisión fijada. Consultadas o descargadas el 6 de diciembre de 2026 en la máquina de medición (AMD Ryzen 5 5600G, 12 hilos, 14 GiB utilizables, Arch Linux, kernel 7.3.4). Las decisiones que salen de aquí están en `vault/CONTRACT.md`.

## Revisiones fijadas (material de terceros)

Cada archivo se verifica por sha256; cada repositorio git por commit. Donde el proyecto publica una huella oficial, coincidió con la descarga.

| Nombre | Versión o commit | URL | sha256 | Verificación oficial |
| --- | --- | --- | --- | --- |
| c-testsuite | `5c7275656d751de0e68b2d340a95b5681858ed07` (2020-03-09, HEAD de `master`) | https://github.com/c-testsuite/c-testsuite | — (git) | commit |
| writing-a-c-compiler-tests | `ae12014d2dec14488f3f80d14df4b6d8e4634d7d` (2026-02-16, HEAD) | https://github.com/nlsandler/writing-a-c-compiler-tests | — (git) | commit |
| GCC (solo `gcc/testsuite/gcc.c-torture`) | 16.2.0 | https://ftp.gnu.org/gnu/gcc/gcc-16.2.0/gcc-16.2.0.tar.xz | `e6738e29597f733270731aa90600f37ffdc045079dfc27ec7e8192cc81085c3e` | tag `releases/gcc-16.2.0` = `78d4ac73dd391005b895a6148cd9831e28e1208b` en el espejo de GitHub; 107 200 820 bytes |
| SQLite (árbol completo) | 3.54.1 | https://sqlite.org/2026/sqlite-src-3540100.zip | `387e7f6cad4797b17848c07d453dc6606917bb356a6cfe5a3abafd38c240c71b` | SHA3-256 `877c6f4996ce7adb368686bce21638de9e3d91534832ad3d9d119037d1bc22ad` publicado en sqlite.org/download.html, coincide |
| SQLite (amalgamación) | 3.54.1 | https://sqlite.org/2026/sqlite-amalgamation-3540100.zip | `0a9c8e34352dad46006aa82836d5383bff9dc6bc9ce5a60553c05aa30e6ad1f9` | SHA3-256 `92281c86e2957f9b9305890f9ac04204caa7b677cc868dc326d942689df28e30` publicado, coincide |
| Lua | 5.4.9 | https://www.lua.org/ftp/lua-5.4.9.tar.gz | `2335b6c582a52654f94612bf10d2f4672805d05329aa6568b1d8cd9e5c6fb8e6` | sha256 publicado en lua.org/ftp, coincide |
| Pruebas de Lua | 5.4.9 | https://www.lua.org/tests/lua-5.4.9-tests.tar.gz | `7d971845f545ffc09fbb3128a86b2c6524161c70d0fdf0154a16e8c00c343fca` | sha256 publicado en lua.org/tests, coincide |
| zlib | 1.4 | https://zlib.net/zlib-1.4.tar.gz | `02dd159783677a749c04adbdd02b55b8a2bcc7e054f51b76b549199a916ad584` | sha256 publicado en zlib.net, coincide |
| bzip2 | 1.0.8 | https://sourceware.org/pub/bzip2/bzip2-1.0.8.tar.gz | `ab5a03176ee106d3f0fa90e381da478ddae405918153cca248e682cd0c4a2269` | — |
| libpng | 1.6.59 | https://download.sourceforge.net/libpng/libpng-1.6.59.tar.xz | `d80dd2a38a37f803cb9b6ac7b14bd6e74ddc3b654780a8380bdf93523fdb4389` | — |
| xz | 5.8.5 | https://github.com/tukaani-project/xz/releases/download/v5.8.5/xz-5.8.5.tar.xz | `753b33d20371fc0765e202763ef7771000b255fcb0b73951cf8c2baa86be47d2` | — |
| pcre2 | 10.49 | https://github.com/PCRE2Project/pcre2/releases/download/pcre2-10.49/pcre2-10.49.tar.bz2 | `53c156e1ba416a20da8e65395daa132da0d80e76910424caca3fcdae7831d384` | — |
| libyaml | 0.2.5 | https://pyyaml.org/download/libyaml/yaml-0.2.5.tar.gz | `c642ae9b75fee120b2d96c712538bd2cf283228d2337df2cf2988e3c02678ef4` | — |
| Csmith | `0cdc710315cfee9035e22ef4363ca479270d1934` (2026-03-01, HEAD) | https://github.com/csmith-project/csmith | — (git) | commit |
| YARPGen | `95bbeab657f1dbcbc37d3b55c6f06455aed02b54` (2026-12-04, HEAD de `main`) | https://github.com/intel/yarpgen | — (git) | commit |

## Especificaciones

- C11: borrador N1570, https://www.open-std.org/jtc1/sc22/wg14/www/docs/n1570.pdf (versión pública final del texto de ISO/IEC 9899:2011).
- ABI System V AMD64: https://gitlab.com/x86-psABIs/x86-64-ABI, commit `e1ce098331da5dbd66e1ffc74162380bcc213236`.
- GNU as y ld 2.47: https://sourceware.org/binutils/docs/as/ y https://sourceware.org/binutils/docs/ld/ (manuales de la versión instalada, binutils 2.47-4).
- Compilación doble diversa: David A. Wheeler, https://arxiv.org/abs/1004.5548.

## Suites y cómo se ejecutan (leído en la revisión fijada)

- c-testsuite, `README.md` y `single-exec`: el runner se invoca como `./runners/single-exec/$NAME archivo.c` y debe salir distinto de 0 si falla; límite de 5 minutos por prueba (`timeout 5m`); `$NAME.skip` es una orden que imprime la lista de pruebas omitidas; `scripts/tapsummary` imprime `pass`, `fail`, `skip` y `total`. 220 pruebas en `tests/single-exec/`, 218 con la etiqueta `portable`.
- writing-a-c-compiler-tests, `README.md` y `test_framework/basic.py`, `runner.py`, `regalloc.py`: `test_compiler CC --chapter N [--extra-credit]`; invoca `CC [opciones] [--etapa | -c | -S | -lm] archivo.c` y espera `archivo` sin extensión; los inválidos deben salir distinto de 0 sin dejar `.s` ni ejecutable; desde el capítulo 19 pasa `--fold-constants --eliminate-unreachable-code --propagate-copies --eliminate-dead-stores` y analiza la salida `-S` (opcodes conocidos en `test_framework/parser/asm.py`; los desconocidos se aceptan como `UNKNOWN`); el capítulo 20 cuenta operandos de pila con base `%rbp`. 692 programas en 53 directorios `invalid_*`; `gcc -std=c11 -pedantic-errors -c` rechaza los 692.
- GCC torture: https://gcc.gnu.org/onlinedocs/gccint/C-Tests.html (`compile/` debe compilar; `execute/` debe compilar, enlazar y correr). En 16.2.0: `compile` 2003 archivos, `execute` 1692 de primer nivel, `execute/ieee` 69. Directivas en `execute`: 141 `dg-additional-options`, 139 `dg-require-effective-target`, 43 `dg-options`, 40 `dg-skip-if`. Clasificación preliminar por expresiones regulares: unas 234 de `execute` y 271 de `compile` usan extensiones fuera de alcance (vectores, `__int128`, complejos, etiquetas como valores, ensamblador en línea, funciones anidadas, etc.).
- SQLite, `doc/testrunner.md` del árbol 3.54.1: `test/testrunner.tcl veryquick` (o sin argumento) corre el conjunto *veryquick*; registra en `testrunner.log` y en la base `testrunner.db`; `--jobs N` fija el paralelismo. El documento habla de una tabla `script`, pero `test/testrunner.tcl` de 3.54.1 crea la tabla `jobs` con `state` en `''`, `ready`, `running`, `done`, `failed`, `omit` o `halt`, y cuenta como malos los trabajos con `state<>'done'`. Si el intérprete no tiene el paquete `sqlite3`, el script se relanza con `./testfixture` del directorio actual. `main.mk` tiene los objetivos `testfixture`, `devtest`, `test`.
- Lua, https://www.lua.org/tests/: `lua -e"_U=true" all.lua`; las suites no sirven entre versiones. `all.lua` de 5.4.9 termina con `print("final OK !!!")` (línea 284).
- zlib 1.4, `Makefile.in`: `test: all teststatic testshared`; con gcc imprime `*** zlib test OK ***`. `configure` decide si el compilador es gcc buscando `gcc` o `clang` en `$cc -v`.
- slimcc, `scripts/linux_thirdparty.bash` en el commit `838d9fb56fe33ab18a6a2daf40bc4050acffc039` (https://github.com/fuhsnn/slimcc): recetas `test_bzip2` (`make CC=$CC test`), `test_libpng`, `test_xz`, `test_libpcre2`, `test_libyaml`, entre más de 300; su ayudante `fix_configure` parchea `lt_prog_compiler_pic`, `lt_prog_compiler_wl` y `lt_prog_compiler_static` en `configure`, cosa que cincel no hace.
- Csmith, `README.md` y `src/RandomProgramGenerator.cpp`: `--seed`, `--output`, `--no-packed-struct`, entre otras; el programa incluye `csmith.h` del directorio `runtime` (con cabeceras generadas por m4 al construir); se construye con cmake.
- YARPGen, `README.md` y `src/options.cpp`: `--seed`, `--std` (`c`, `c++`, `ispc`, `sycl`; por defecto `c++`), `--emit-align-attr` (por defecto `some`), `--emit-pragmas` (por defecto `some`), `-o/--out-dir`; genera `driver.c`, `func.c` e `init.h`; se construye con cmake.

## Medición y herramientas

- Cachegrind, https://valgrind.org/docs/manual/cg-manual.html (Valgrind 3.28.0 en la web; 3.25.1 en Arch): `valgrind --tool=cachegrind prog` imprime `I refs:` = instrucciones ejecutadas; `--cachegrind-out-file` fija el archivo de salida.
- SQLite, https://www.sqlite.org/cpu.html: mide con cachegrind por su repetibilidad (7 o más dígitos) frente al reloj (uno).
- perf stat, https://man7.org/linux/man-pages/man1/perf-stat.1.html: `-x SEP` salida CSV, `-e` evento, `-r` repeticiones; modificador `:u` de evento = solo espacio de usuario (https://man7.org/linux/man-pages/man1/perf-list.1.html).
- Permisos de perf, https://docs.kernel.org/admin-guide/perf-security.html: con `perf_event_paranoid >= 2` se permite medir por proceso en espacio de usuario. En esta máquina vale 2.
- GitHub Actions: `actions/checkout` tag `v7` = `3d3c42e5aac5ba805825da76410c181273ba90b1` (README de v7: `uses: actions/checkout@v7`, runtime node24); imágenes en https://github.com/actions/runner-images: `ubuntu-latest` = `ubuntu-26.04`.

## Observado en esta máquina

- Herramientas instaladas: gcc 16.2.1 (20260810), clang 23.1.5, GNU as y ld 2.47, glibc 2.44, Python 3.14.10 (con módulo `sqlite3`, SQLite 3.54.1), GNU Make 4.4.1, git 2.56.1, `file`, `unshare`, `taskset`, `prlimit`, `/usr/bin/time`, `m4`, `g++`. Faltan: tcc, valgrind, tclsh, cmake, perf, hyperfine, strace.
- Paquetes de Arch (`pacman -Si`, repositorio extra): `tcc` 0.9.27.r1337.gb39cbc70-1, `valgrind` 3.25.1-9, `tcl` 8.6.16-1, `cmake` 4.5.1-1, `perf` 7.3.6-1, `hyperfine` 2.0.0-1.
- `unshare -rn true` funciona sin privilegios. `perf_event_paranoid` = 2. Gobernador `powersave`.
- Enlace directo sin el driver de gcc: `ld -m elf_x86_64 --dynamic-linker /lib64/ld-linux-x86-64.so.2 /usr/lib/crt1.o /usr/lib/crti.o x.o -lm -lc /usr/lib/crtn.o` produce un ejecutable que corre, incluidos constructores; lo mismo con `-pie` y `Scrt1.o`. `-static` falla por `_Unwind_Resume` y `__gcc_personality_v0` (exigen libgcc).
- La glibc 2.44 tiene caminos para compiladores no GNU: `sys/cdefs.h` define `__attribute__(xyz)` y `__extension__` vacíos y `__inline` como `inline`; `math.h` define `HUGE_VAL` como `1e10000` y `NAN` como `(0.0f / 0.0f)`; `limits.h` define todos los límites sin `#include_next`. `stdc-predef.h` define `__STDC_IEC_559_COMPLEX__` salvo que `__GCC_IEC_559_COMPLEX` valga 0. Faltan en `/usr/include`: `stddef.h`, `stdarg.h`, `stdbool.h`, `float.h`, `stdalign.h`, `stdnoreturn.h`, `iso646.h`.
- Línea base con gcc, sin red (`unshare -rn`): Lua 5.4.9 `all.lua` 0.7 s y `final OK !!!`; zlib 1.4 `make test` con `*** zlib test OK ***`; bzip2 `make test` 4 s; libyaml `make check` 6 s (2/2); pcre2 17 s (3/3); xz 19 s (25/25); libpng 34 s (36/36), los cuatro últimos con `./configure --disable-shared` y `make -j4`.
- Amalgamación de SQLite (9 582 521 bytes): gcc -O0 3.18 s y 315 296 KiB; gcc -O2 24.32 s y 374 852 KiB; clang -O0 1.51 s y 188 808 KiB. speedtest1 `--memdb`: `--size 100` 7.43 s (-O0) y 2.30 s (-O2); `--size 25` 1.62 s y 0.49 s.
- Cargas de medición con gcc -O0: `lua -e"_U=true" constructs.lua` 2.1 s; `minigzip -9` sobre `sqlite3.c` 1.13 s y descompresión 0.08 s; `bzip2 -9 -c` 1.05 s y `-d -c` 0.33 s. `heavy.lua` de las pruebas de Lua agota la memoria y no se usa.
- YARPGen `--std=c --emit-align-attr=none --emit-pragmas=none`, semillas 1–40: 27 de 40 generan 12–16 KiB; las de más de 48 KiB fallan a menudo con gcc (reubicaciones fuera de rango o tiempo agotado); la semilla 1 genera 540 KiB y no enlaza con gcc -O0.

## Antecedentes (referencia, sin código reutilizado)

- Kefir: https://git.protopopov.lv/kefir/plain/README.md (torture: 537 fallas de 3445 entre compile y execute; arranque en dos etapas; 14 proyectos externos).
- slimcc: https://github.com/fuhsnn/slimcc (etapa 2 idéntica desde gcc, clang y tcc; `-fno-pie -no-pie`).
- chibicc: https://github.com/rui314/chibicc (Git, SQLite, libpng; sin optimizador).
- CCC: https://anthropic.com/engineering/building-c-compiler y https://github-users.yhajoa.workers.dev/anthropics/claudes-c-compiler/pull/5 (hola mundo roto por rutas de cabeceras de GCC fijas).

## Huecos que siguen abiertos

- Duración y memoria de SQLite `veryquick` en el 5600G: se registran al cerrar K2 (Tcl no instalado en K0).
- Proceso, reglas y edad para aparecer en c-testsuite.github.io y en Compiler Explorer: no publicados.
- Resultados de CCC en c-testsuite y torture: no publicados.
