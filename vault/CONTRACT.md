# Contrato de cincel

Fuente única de qué debe hacer cincel y de las decisiones cerradas. Las fuentes y versiones fijadas están en `vault/RESEARCH.md`; los límites, solo en `LIMITATIONS.md`.

Convención: **hecho** = observado y citado; **diseño** = decisión aceptada aquí; **hipótesis** = sin comprobar todavía.

## 1. Qué es

cincel es un compilador de C11 propio, escrito desde cero en C11, que genera ensamblador x86-64 (sintaxis AT&T) para Linux con la ABI System V, ensambla y enlaza con `as` y `ld` del sistema contra la glibc del sistema, y se compila a sí mismo. Su corrección y su rendimiento se demuestran solo con material de terceros de versión fijada.

Propio significa: preprocesador, análisis léxico y sintáctico, semántica, representación intermedia, optimización y generación de código escritos en este repositorio. No se usa ni se copia código de LLVM, GCC, QBE, tcc, chibicc, slimcc, cproc, Kefir, CCC ni de otro compilador; esos proyectos solo se miden o se leen como referencia pública.

## 2. Requisitos del sistema

### 2.1 Lenguaje

- C11 hospedado (ISO/IEC 9899:2011) con todo lo obligatorio: preprocesador completo (macros de función, `#`, `##`, `__VA_ARGS__`, `_Pragma`, `#include_next` no hace falta, `#line`, `#error`, `#pragma once`), todos los tipos enteros y de coma flotante, `long double` de 80 bits en x87, campos de bits, estructuras y uniones anónimas, designadores, literales compuestos, `_Generic`, `_Static_assert`, `_Alignas`/`_Alignof`, `_Noreturn`, `_Thread_local`, VLA, definiciones de función al estilo K&R, `restrict`, `inline` con la semántica de C99/C11, cadenas `u8`/`u`/`U`/`L` y caracteres anchos.
- Opcionales de C11: VLA sí; `_Complex` no (`__STDC_NO_COMPLEX__` vale 1); `_Atomic` no (`__STDC_NO_ATOMICS__` vale 1); `<threads.h>` lo aporta la glibc y `__STDC_NO_THREADS__` no se define.
- Extensiones GNU mínimas, todas sin definir `__GNUC__`: `__attribute__((...))` (se analiza siempre; se respetan `aligned`, `packed`, `noreturn`, `weak`, `alias`, `section`, `visibility`, `constructor`, `destructor`, `used`, `unused`, `cleanup` no), etiquetas `__asm__("nombre")` en declaraciones, `__extension__`, palabras alternativas (`__inline__`, `__restrict__`, `__volatile__`, `__const__`, `__signed__`, `__alignof__`, `__typeof__`, `typeof`), expresiones-sentencia `({ ... })`, rangos `case a ... b:`, y los builtins de la sección 2.6.
- Fuera de alcance: ensamblador en línea, funciones anidadas, etiquetas como valores (`&&etiqueta`, `goto *p`), tipos vectoriales, `__int128`, `_FloatN`, `__builtin_apply`, `#pragma pack`.

### 2.2 Macros predefinidas

cincel define `__STDC__ 1`, `__STDC_VERSION__ 201112L` (199901L con `-std=c99`/`gnu99`; sin definir con `-std=c89`/`c90`/`gnu89`/`-ansi`), `__STDC_HOSTED__ 1`, `__STDC_NO_ATOMICS__ 1`, `__STDC_NO_COMPLEX__ 1`, `__STDC_UTF_16__ 1`, `__STDC_UTF_32__ 1`, `__x86_64__ 1`, `__x86_64 1`, `__amd64__ 1`, `__amd64 1`, `__linux__ 1`, `__linux 1`, `__unix__ 1`, `__unix 1`, `__gnu_linux__ 1`, `__ELF__ 1`, `__LP64__ 1`, `_LP64 1`, `__CHAR_BIT__ 8`, los `__SIZEOF_*__` de los tipos básicos, `__ORDER_LITTLE_ENDIAN__ 1234`, `__ORDER_BIG_ENDIAN__ 4321`, `__BYTE_ORDER__ __ORDER_LITTLE_ENDIAN__`, `__CINCEL__ 1`, `__GCC_IEC_559 2` y `__GCC_IEC_559_COMPLEX 0`. Antes de la unidad de traducción preincluye `stdc-predef.h` si existe en la ruta del sistema; con los dos últimos macros, la glibc define `__STDC_IEC_559__` y no `__STDC_IEC_559_COMPLEX__`. `__DATE__` y `__TIME__` salen de `SOURCE_DATE_EPOCH` si está definida y, si no, valen `"Jan  1 1970"` y `"00:00:00"`.

El programa `tests/predef.c` imprime, una por línea, `NOMBRE VALOR` con el texto de la expansión (o `NOMBRE undefined`), y su salida con `cincel tests/predef.c` coincide byte a byte con `tests/predef.expected`, cuyo contenido exacto es:

```
__STDC__ 1
__STDC_VERSION__ 201112L
__STDC_HOSTED__ 1
__STDC_NO_ATOMICS__ 1
__STDC_NO_COMPLEX__ 1
__STDC_NO_THREADS__ undefined
__STDC_NO_VLA__ undefined
```

### 2.3 Cabeceras y bibliotecas

- Cabeceras propias, incrustadas en el binario como cadenas en `src/headers.c` y servidas desde una ruta virtual que se busca primero: `stddef.h`, `stdarg.h`, `stdbool.h`, `float.h`, `stdalign.h`, `stdnoreturn.h`, `iso646.h`. Todo lo demás viene de la glibc instalada.
- Orden de búsqueda de `<...>`: directorios `-I`, cabeceras incrustadas, `-isystem`, `/usr/local/include`, `/usr/include/x86_64-linux-gnu` si existe, `/usr/include`, `-idirafter`. `"..."` busca antes en el directorio del archivo que incluye y en `-iquote`. `-nostdinc` quita las rutas del sistema y las incrustadas. Un `-I` que nombra un directorio del sistema de esta lista (o uno dado con `-isystem`) se ignora en la posición de `-I`, como en gcc: el directorio conserva su lugar y su condición de directorio del sistema (`tclConfig.sh` pasa `-I/usr/include` a `testfixture` de SQLite).
- Nunca se usan rutas de GCC ni de clang ni se invoca a otro compilador para encontrarlas.
- Enlace: `ld` directo con `-m elf_x86_64 --dynamic-linker /lib64/ld-linux-x86-64.so.2`, `crt1.o` (o `Scrt1.o` con `-pie`), `crti.o`, los objetos, `-lc` y `crtn.o`. `crt1.o` y las bibliotecas se buscan, en orden, en `-L`, `/usr/local/lib`, `/usr/lib/x86_64-linux-gnu`, `/lib/x86_64-linux-gnu`, `/usr/lib64`, `/lib64`, `/usr/lib`, `/lib`. Sin `crtbegin.o`, `crtend.o` ni `libgcc`. `-static` se rechaza con un mensaje de error.

### 2.4 Interfaz de línea de órdenes (tipo `cc`)

`cincel [opciones] archivos...` acepta archivos `.c`, `.i`, `.s`, `.S` (solo se ensambla tras preprocesar), `.o`, `.a` y `.so`, y `-` como C en la entrada estándar con `-x c`.

| Opción | Efecto |
| --- | --- |
| `-E` | Solo preprocesa; escribe en la salida estándar o en `-o`. Emite marcadores `# n "archivo"` y conserva `#pragma`; no deja ninguna otra directiva. |
| `-S` | Compila a ensamblador (`.s`). |
| `-c` | Compila y ensambla a objeto ELF relocalizable. |
| `-o archivo` | Nombre de salida. Sin `-o`: `a.out`, `x.o` o `x.s` en el directorio actual. |
| `-I`, `-iquote`, `-isystem`, `-idirafter`, `-nostdinc`, `-include archivo` | Rutas y preinclusión. |
| `-D nombre[=valor]`, `-U nombre` | En el orden de la línea de órdenes. |
| `-std=c89/c90/gnu89/c99/gnu99/c11/gnu11/c17/gnu17`, `-ansi` | Modo de lenguaje. `c17` y `gnu17` se tratan como C11, con `__STDC_VERSION__` 201710L. |
| `-O0`, `-O`, `-O1`, `-O2`, `-O3`, `-Os` | `-O0` sin optimizar; las demás activan la tubería completa de optimización (sección 4.3). |
| `-fpermissive` | Declaraciones implícitas de función, `int` implícito, comparación de punteros de tipos distintos y un `;` suelto en ámbito de archivo (fuera de las funciones) pasan a aviso; ver 2.5. |
| `-fPIC`, `-fpic`, `-fPIE`, `-fpie`, `-fno-pic`, `-fno-pie` | Aceptadas; el código siempre es independiente de posición. |
| `-shared`, `-pie`, `-no-pie`, `-rdynamic` | Tipo de enlace; por defecto ejecutable no PIE. |
| `-l`, `-L`, `-Wl,a,b`, `-Xlinker x`, `-pthread` | Pasan a `ld` (`-pthread` añade `-lpthread`). |
| `-M`, `-MM`, `-MD`, `-MMD`, `-MF`, `-MT`, `-MQ`, `-MP` | Dependencias al estilo de make. |
| `-w`, `-W...`, `-g...`, `-f...` desconocidas, `-m64`, `-march=...`, `-pipe`, `-pedantic`, `-pedantic-errors` | Aceptadas e ignoradas sin error (cincel ya aplica la regla de diagnósticos de 2.5). |
| `-v` | Imprime versión y órdenes ejecutadas en la salida de error. |
| `--version` | Imprime `cincel <versión>` en la primera línea. |
| `-###` | Imprime las órdenes que ejecutaría, sin ejecutarlas. |
| `-x c`, `-x assembler`, `-x assembler-with-cpp`, `-x none` | Lenguaje de los archivos siguientes. |

- `as` y `ld` se buscan en `PATH` y se ejecutan con `fork` y `execvp`; los temporales van en `$TMPDIR` (o `/tmp`) y se borran al salir.
- Ni `-v` ni `--version` contienen las cadenas `gcc` ni `clang` (los `configure` de terceros buscan esas cadenas para decidir banderas).

### 2.5 Diagnósticos y códigos de salida

- Toda violación de restricción o de sintaxis de C11 es error: mensaje `archivo:línea:columna: error: ...` en la salida de error, código de salida 1 y ningún archivo de salida (se borra lo parcial).
- La regla es la del estándar, no la de `-pedantic` de gcc: lo que C11 no prohíbe por restricción o sintaxis (por ejemplo, convertir entre puntero a objeto y puntero a función) se acepta. Los 692 programas de `invalid_*` de writing-a-c-compiler-tests son violaciones de restricción o de sintaxis de C11 (hecho: `gcc -std=c11 -pedantic-errors -c` rechaza los 692 en esta máquina), entre ellas `{}` vacío, estructura sin miembros, `;` sobrante en una lista de miembros, comparar punteros de tipos distintos, cadena más larga que su arreglo, secuencia de escape desconocida, aritmética con `void *` y declaración tras etiqueta.
- La declaración implícita de función, el `int` implícito, la asignación entre punteros incompatibles, la comparación de punteros de tipos distintos (y de puntero con entero distinto de una constante de puntero nulo) y la conversión implícita entre entero y puntero son error en C99 y C11, y aviso con `-std=c89/gnu89/-ansi` o `-fpermissive`. Un `;` suelto en ámbito de archivo es error de sintaxis y solo pasa a aviso con `-fpermissive`.
- Un fallo interno termina con código 70 y mensaje `internal error`. cincel no instala manejadores de `SIGSEGV`, `SIGBUS`, `SIGILL`, `SIGFPE` ni `SIGABRT`: un fallo real debe verse como muerte por señal.
- Recursión del analizador acotada (profundidad máxima documentada en el código) para que una entrada patológica dé error y no desborde la pila.

### 2.6 Builtins

`__builtin_va_list`, `__builtin_va_start`, `__builtin_va_arg`, `__builtin_va_end`, `__builtin_va_copy`, `__builtin_offsetof`, `__builtin_expect`, `__builtin_constant_p`, `__builtin_unreachable`, `__builtin_trap`, `__builtin_abort`, `__builtin_exit`, `__builtin_alloca`, `__builtin_memcpy`, `__builtin_memset`, `__builtin_memcmp`, `__builtin_memmove`, `__builtin_strlen`, `__builtin_strcmp`, `__builtin_strcpy`, `__builtin_printf`, `__builtin_puts`, `__builtin_putchar`, `__builtin_malloc`, `__builtin_free`, `__builtin_abs`, `__builtin_labs`, `__builtin_llabs`, `__builtin_fabs`, `__builtin_fabsf`, `__builtin_fabsl`, `__builtin_copysign`, `__builtin_huge_val`, `__builtin_huge_valf`, `__builtin_huge_vall`, `__builtin_inf`, `__builtin_inff`, `__builtin_infl`, `__builtin_nan`, `__builtin_nanf`, `__builtin_nanl`, `__builtin_isnan`, `__builtin_isinf`, `__builtin_signbit`, `__builtin_bswap16`, `__builtin_bswap32`, `__builtin_bswap64`, `__builtin_clz`, `__builtin_ctz`, `__builtin_popcount`, `__builtin_ffs` y sus variantes `l`/`ll`, `__builtin_add_overflow`, `__builtin_sub_overflow`, `__builtin_mul_overflow`, `__builtin_types_compatible_p`, `__builtin_choose_expr`, `__builtin_object_size` (devuelve `(size_t)-1` o 0 según el tipo), `__builtin_prefetch` (sin efecto), `__builtin_assume_aligned`. Los que nombran una función de la libc se compilan como llamada a ella cuando no hay versión en línea.

### 2.7 Salida y ABI

- Ensamblador AT&T para GNU `as`; marco de pila con `%rbp`; código siempre independiente de posición: datos y funciones locales por `sym(%rip)`, símbolos globales externos por `sym@GOTPCREL(%rip)`, llamadas externas por `call sym@PLT`, `_Thread_local` por TLS de modelo *initial-exec* (`@GOTTPOFF`) y *local-exec* (`@TPOFF`) en ejecutables.
- ABI System V AMD64 completa: clasificación de estructuras y uniones por valor (INTEGER, SSE, MEMORY, X87), funciones variádicas con `%al`, `va_list` de la ABI, `long double` en x87 por memoria, campos de bits con la disposición de la ABI, retorno de estructuras grandes por `%rdi` oculto. Objetos de cincel y de gcc se enlazan entre sí en ambos sentidos.
- Cada objeto lleva `.ident "cincel <versión>"` (sección `.comment`) y `.section .note.GNU-stack,"",@progbits`.

### 2.8 Determinismo

La misma entrada con las mismas opciones produce `.s`, `.o` y ejecutables idénticos byte a byte, sin importar el directorio de trabajo, la hora, el entorno o el compilador que construyó a cincel. No hay iteración sobre tablas indexadas por dirección de memoria, ni marcas de tiempo, ni rutas absolutas en la salida (la directiva `.file` usa el nombre tal como se pasó en la línea de órdenes).

### 2.9 Recursos

cincel solo enlaza contra la libc (`ldd` lista `libc.so.6`, el cargador y `linux-vdso`); no usa `libm`. Memoria residente máxima al compilar la amalgamación de SQLite 3.54.1 con `-O2 -c`: 1024 MiB o menos. Toda la verificación corre en menos de 14 GiB y sin red, una vez llena la caché.

## 3. Estructura del repositorio y órdenes

| Ruta | Contenido |
| --- | --- |
| `Makefile` | Construcción y entradas únicas. |
| `src/` | Código de cincel (C11). |
| `tests/` | Pruebas propias junto al código: `tests/run.py`, `tests/c/` (programas que se autoverifican: salen 0 y, si existe `x.expected`, su salida estándar coincide), `tests/err/` (programas que cincel debe rechazar), `tests/driver/` (scripts `sh` que prueban la interfaz), `tests/predef.c` y `tests/predef.expected`. |
| `scripts/` | Arneses de suites de terceros, proyectos reales, arranque, medición y publicación. POSIX `sh` o Python 3 de la biblioteca estándar. |
| `scripts/thirdparty.json` | Lista fijada de material de terceros: nombre, URL, sha256 o commit, y directorio de extracción. |
| `results/` | Mediciones y reportes publicados (`measure.json`, `suites.json`), de los que se regenera el README. |
| `.cache/` | Caché local ignorada por git: `.cache/dl/` (descargas), `.cache/src/` (extracciones prístinas, nunca se modifican). |
| `build/` | Todo lo generado, ignorado por git. `build/cincel` es el binario. |

Órdenes de `make` (todas con el repositorio como directorio actual):

| Orden | Qué hace |
| --- | --- |
| `make` | Construye `$(BUILDDIR)/cincel` (por defecto `build/cincel`) con `$(CC)` (por defecto `cc`), `-std=c11 -O2` más `$(EXTRA_CFLAGS)` y `$(EXTRA_LDFLAGS)`. `make CC=X BUILDDIR=D` debe funcionar con X = gcc, clang, tcc o un cincel. |
| `make check` | Construye con `-std=c11 -pedantic -Wall -Wextra -Werror` y corre `python3 tests/run.py`. Es el comando único de chequeo y lo corre el CI. No necesita red ni la caché. |
| `make fetch` | Descarga y verifica todo `scripts/thirdparty.json` en `.cache/`. Es el único paso con red. |
| `make verify` | Corre, sin red, todos los arneses de `scripts/` (incluida la medición desde K3) y deja sus salidas crudas en `build/verify/`. Sale distinto de 0 si algún paso sale distinto de 0. |
| `make measure` | Corre solo la medición de rendimiento y escribe `build/measure/measure.json`. |
| `make results` | `make verify`, escribe `results/measure.json` y `results/suites.json` desde las salidas crudas y regenera el README. |
| `make readme` | Regenera la tabla de resultados del README desde `results/` sin medir nada. |

`python3 tests/run.py [--cincel RUTA]` compila cada prueba con `-O0` y con `-O1`, y sale 0 solo si todas pasan.

## 4. Arquitectura

### 4.1 Tubería

`main.c` (driver) → `lex.c` (tokens) → `pp.c` (preprocesador) → `parse*.c` (análisis y semántica a un AST con tipos) → `lower.c` (AST a IR) → [`-O1`: `ssa.c`, `opt_*.c`] → `x86.c` (IR a MIR x86-64) → [`-O1`: `regalloc.c`] → `emit.c` (texto de ensamblador) → `as` → `ld`. Utilidades en `util.c`; tipos en `type.c`; ABI en `abi.c`; cabeceras en `headers.c`; declaraciones comunes en `cincel.h`. Los nombres de archivo son guía: un mini sprint puede partir un módulo si lo justifica en el commit.

### 4.2 Representación intermedia (dos niveles bajo el AST)

1. **IR**: independiente de la máquina; funciones como grafo de bloques básicos con instrucciones de tres direcciones sobre registros virtuales tipados (i8, i16, i32, i64, ptr, f32, f64, f80) y ranuras de pila para variables locales (`alloca`, cargas y almacenamientos explícitos). Con `-O1` las ranuras escalares cuya dirección no escapa se promueven a SSA con nodos phi.
2. **MIR**: instrucciones x86-64 reales con operandos que pueden ser registros virtuales, antes de asignar registros. Con `-O0` cada registro virtual vive en una ranura de pila; con `-O1` lo asigna `regalloc.c`.

Memoria: arena por unidad de traducción para tokens y AST, y arena por función para IR y MIR que se libera al emitir la función. Las tablas hash iteran en orden de inserción.

### 4.3 Optimización (`-O1` y equivalentes), en este orden

1. Promoción a SSA (dominadores, fronteras de dominancia, phi mínimo podado).
2. Propagación de constantes condicional dispersa (SCCP) con plegado y eliminación de ramas inalcanzables.
3. Propagación de copias.
4. Numeración de valores dentro de cada bloque (eliminación de subexpresiones comunes locales).
5. Eliminación de código muerto y de almacenamientos muertos; simplificación del grafo de control.
6. Salida de SSA con copias paralelas.
7. Asignación de registros por coloreo de grafos (Chaitin-Briggs) con coalescencia conservadora (Briggs y George), registros preservados por la ABI y derrame por costo.
8. Mirilla sobre el MIR (movimientos redundantes, saltos a la siguiente instrucción, comparaciones con cero).

No hay inlining, optimización de bucles ni vectorización en esta versión.

## 5. Material de terceros

Versiones, URL y huellas en `vault/RESEARCH.md` (sección «Revisiones fijadas»), copiadas a `scripts/thirdparty.json`. Reglas:

- La red solo se usa en `make fetch`. Cada archivo se comprueba por sha256 y cada repositorio git por commit.
- Ningún programa de terceros se modifica. Las construcciones fuera del árbol (SQLite) dejan el árbol prístino; las construcciones dentro del árbol trabajan sobre una copia en `build/` cuyos `.c` y `.h` son idénticos a los del archivo original.
- Opciones de `configure` y de `make` sí se permiten (por ejemplo `--disable-shared`), y se publican.

## 6. Arneses y formatos de salida

Todos los arneses leen `CINCEL` del entorno (por defecto `build/cincel`), escriben sus salidas crudas en `build/verify/` y salen con 0 si el criterio se cumple, 1 si no, y 77 si falta una herramienta o un permiso del sistema (nunca otro código para esos casos).

| Arnés | Salida exigida |
| --- | --- |
| `scripts/hello.sh` | Compila `int main(void){puts("hola");}` con `#include <stdio.h>` como `cincel hola.c -o hola` sin `-I`; compara la salida con `hola`. |
| `scripts/cc-interface.sh` | Ejercita `-E`, `-S`, `-c`, `-o`, `-I`, `-D`, `-U` y `-std=c11` sobre archivos fijos de `tests/driver/`; comprueba con `file` que `-c` da `ELF 64-bit LSB relocatable, x86-64`, que `as` acepta la salida de `-S` y que `-E` no deja directivas. |
| `scripts/c-testsuite.sh` | Copia `scripts/c-testsuite/cincel` y `scripts/c-testsuite/cincel.skip` a `runners/single-exec/` de la copia de trabajo de c-testsuite, corre `./single-exec cincel \| ./scripts/tapsummary` y guarda `build/verify/c-testsuite.tap` y `build/verify/c-testsuite.summary`. El runner compila y enlaza con `$CINCEL -std=c11 -O1 ... -lm` (las funciones de `<math.h>` son de la biblioteca de C, y la glibc las tiene en `libm`). `cincel.skip` es un script `sh` cuyas líneas de salida son rutas `./tests/single-exec/NNNNN.c`; cada `echo` de ruta lleva en la misma línea `# motivo: <texto>`. |
| `scripts/wacc/cincel-wacc` | Envoltura para `test_compiler`: `cincel-wacc [opciones] X.c` produce `X` (ejecutable), `-c` produce `X.o`, `-S` produce `X.s`; cualquiera de `--fold-constants`, `--eliminate-unreachable-code`, `--propagate-copies`, `--eliminate-dead-stores` se traduce a `-O1`; `--lex`, `--parse`, `--validate`, `--tacky`, `--codegen` compilan hasta `-S` en un temporal sin dejar salida. Solo invoca `$CINCEL`. |
| `scripts/wacc.sh N [opciones]` | Corre `./test_compiler <ruta de cincel-wacc> --chapter N [opciones]` en la copia de trabajo de la suite y guarda la salida en `build/verify/wacc-N.log`. |
| `scripts/invalid.py` | Compila cada `.c` bajo un directorio `invalid_*` de writing-a-c-compiler-tests; imprime `INVALID total=N ok=M`; ok = código de salida distinto de 0, sin muerte por señal y sin ejecutable. |
| `scripts/torture.py execute` | Compila, enlaza (`-lm`) y ejecuta cada `gcc.c-torture/execute/*.c` (sin `ieee/`) con `-O1 -w` y las opciones de modo de la sección 7; imprime `TORTURE-EXEC total=N pass=P fail=F skip=S`; escribe `build/verify/torture-execute.tsv` con columnas `test`, `status` (`pass`, `fail`, `skip`), `reason`, `flags`. |
| `scripts/torture.py compile` | Compila con `-c` cada `gcc.c-torture/compile/*.c`; imprime `TORTURE-COMPILE total=N pass=P crash=C` (más `fail=F` al final si quiere); escribe `build/verify/torture-compile.tsv` con `status` en `pass`, `fail`, `crash`. `crash` = muerte por señal o tiempo agotado. Un archivo con `dg-error` pasa si cincel lo rechaza sin señal; los demás pasan si salen 0. |
| `scripts/sqlite.sh` | Configura fuera del árbol, en `build/sqlite/`, el árbol prístino `.cache/src/sqlite-src-3540100` con `CC=$CINCEL`; construye `testfixture` y `sqlite3` con `make CFLAGS='-O2 -fpermissive'` (`configure` corre con las opciones por defecto de cincel); corre `test/testrunner.tcl veryquick` desde `build/sqlite/`; pasa si en `build/sqlite/testrunner.db` la tabla `jobs` no tiene filas con `state` distinto de `done` u `omit` y tiene al menos una `done`; sale 77 si falta `tclsh` o `tclConfig.sh`. |
| `scripts/lua.sh` | Construye Lua 5.4.9 en una copia en `build/lua/` con `make linux CC=$CINCEL`; corre `../src/lua -e"_U=true" all.lua` en el directorio de pruebas; exige salida 0 y la línea `final OK !!!`. |
| `scripts/zlib.sh` | En una copia en `build/zlib/`: `CC=$CINCEL ./configure && make test`; exige `*** zlib test OK ***` y salida 0. |
| `scripts/projects.py` | Construye y prueba cada proyecto adicional (sección 7) en `build/projects/<nombre>/`; imprime una línea `PASS <nombre>` o `FAIL <nombre>` por proyecto y guarda el registro de la suite en `build/projects/<nombre>/test.log`. |
| `scripts/bootstrap.sh [gcc\|clang\|tcc]` | Etapa 1 = `make CC=<raíz> BUILDDIR=build/boot-<raíz>/s1`; etapa 2 = `make CC=<etapa1> BUILDDIR=build/boot-<raíz>/s2`; etapa 3 igual desde la etapa 2. Exige `cmp s2/cincel s3/cincel`. Sin argumento hace las tres raíces y exige que las tres etapas 2 sean idénticas; sale 77 si falta clang o tcc. |
| `scripts/stage-equiv.sh` | Corre c-testsuite y torture execute con la etapa 1 y con la etapa 2 (raíz gcc) y exige `diff` vacío entre los reportes. |
| `scripts/determinism.sh` | Compila `sqlite3.c` de la amalgamación con `-O2 -S` y `-O2 -c` en dos directorios distintos; exige sha256 iguales. |
| `scripts/sanitize.sh` | Construye `make CC=gcc BUILDDIR=build/asan EXTRA_CFLAGS='-fsanitize=address,undefined -fno-omit-frame-pointer' EXTRA_LDFLAGS='-fsanitize=address,undefined'`; corre c-testsuite y `tests/run.py` con ese binario; exige cero líneas de `AddressSanitizer`, `LeakSanitizer` y `runtime error:` en la salida de error. |
| `scripts/independence.sh` | `ldd` del binario; sin `.gitmodules`; sin código de otros compiladores versionado; las herramientas que cincel ejecuta (registradas con envolturas en `PATH`) son exactamente las declaradas en el README: `as` y `ld`. |
| `scripts/csmith.py` | Semillas 1..5000 (sección 7), cincel con `-fpermissive`; imprime `CSMITH seeds=S mismatch=M cincel_crash=C timeouts=T gcc_fail=G`; escribe `build/verify/csmith.tsv` (`seed`, `status`, `detail`). |
| `scripts/yarpgen.py` | Semillas 1..2000 (sección 7); imprime `YARPGEN seeds=Y mismatch=M cincel_crash=C oversize=O timeouts=T gcc_fail=G max_rss_mib=R`; escribe `build/verify/yarpgen.tsv` (`seed`, `status`, `detail`, `max_rss_kib`). |
| `scripts/measure.py` | Escribe `build/measure/measure.json` (sección 8). |
| `scripts/ratios.py` | Lee un `measure.json`; imprime `RUNTIME geomean=<x> threshold=1.00` y `COMPILE geomean=<x> threshold=1.00`; sale 0 solo si ambos cumplen. |
| `scripts/instructions.sh` | Cachegrind sobre speedtest1 de cincel y de gcc -O0; imprime `INSTRUCTIONS cincel=<n> gcc_O0=<n> ratio=<x>`; 0, 1 o 77. |
| `scripts/perfstat.sh` | `perf stat -x, -e cycles:u` sobre speedtest1 de cincel y de gcc -O0; escribe el resultado en el JSON; 77 si `perf` falta o no tiene permiso. |
| `scripts/memory.py` | Mide la memoria máxima de cincel con la amalgamación y lee el máximo registrado por `make verify` en `build/verify/maxrss.tsv`; imprime `MEMORY cincel_sqlite_mib=<n> max_step_mib=<n>`; 0 o 1. |
| `scripts/offline.sh` | `unshare -rn make verify`; 77 si el sistema no permite el espacio de nombres. |
| `scripts/readme.py` | Reescribe en `README.md` solo lo que hay entre `<!-- results:begin -->` y `<!-- results:end -->`, desde `results/measure.json` y `results/suites.json`. Determinista. |

`make verify` guarda la salida estándar y de error de cada paso en `build/verify/<paso>.log` y registra la memoria residente máxima de su árbol de procesos (`os.wait4`) en `build/verify/maxrss.tsv` (`paso`, `max_rss_kib`). Nombres de paso: `hello`, `cc-interface`, `c-testsuite`, `wacc-18`, `wacc-20`, `invalid`, `independence`, `torture-execute`, `torture-compile`, `sqlite`, `lua`, `zlib`, `projects`, `bootstrap`, `stage-equiv`, `determinism`, `sanitize`, `csmith`, `yarpgen`, `measure`, `ratios`, `instructions`, `perfstat`, `memory`; cada mini sprint agrega los suyos.

Los TSV de `csmith.py` y `yarpgen.py` tienen una línea por semilla, sin cabecera o con la cabecera exacta de sus columnas, y `status` en `ok`, `mismatch`, `cincel_crash`, `timeout`, `gcc_fail` (y `oversize` en YARPGen). Los de `torture.py` siguen la misma regla de cabecera.

## 7. Reglas de las suites y umbrales

- **c-testsuite**: aprobadas ≥ 213 de 220 (las 7 restantes usan extensiones de gcc que la sección 2.5 obliga a rechazar: 00095, 00144, 00170, 00209, 00210, 00213, 00216); ninguna prueba supera 5 minutos; omisiones solo en `cincel.skip` con motivo.
- **gcc.c-torture/execute** (GCC 16.2.0, 1692 archivos de primer nivel): `P/(N−S) ≥ 0.90`, `S ≤ 300`, y cada omisión con un motivo de esta lista cerrada: `vector-ext`, `int128`, `complex`, `nested-function`, `label-values`, `inline-asm`, `untyped-call`, `return-address`, `atomic`, `mode-attr`, `scalar-storage-order`, `float-ext`, `setjmp-builtin`, `expensive`, `target-specific`, `multi-file`. Límites: 60 s para compilar, 10 s para ejecutar.
- **gcc.c-torture/compile** (misma versión, 2003 archivos): `crash = 0` y `P/N ≥ 0.80`.
- **Opciones de modo de torture**: si `dg-options` o `dg-additional-options` contienen `-std=gnu89`, `-std=c89`, `-std=c90`, `-ansi`, `-traditional` o `-fpermissive`, se pasa `-std=gnu89`; si contienen `-std=c99`/`gnu99`, se pasa `-std=gnu99`; cualquier otra opción se ignora.
- **writing-a-c-compiler-tests**: `--chapter 18 --extra-credit` sin fallas al cerrar K1; `--chapter 20` sin fallas al cerrar K3.
- **Diagnósticos**: los 692 programas de `invalid_*` rechazados.
- **Proyectos adicionales** (5, de las listas públicas de slimcc y chibicc, todos con suite que corre sin red, comprobado con gcc en esta máquina): bzip2 1.0.8 (`make CC=$CINCEL test`), libpng 1.6.59, xz 5.8.5, pcre2 10.49 y libyaml 0.2.5 (estos cuatro con `./configure CC=$CINCEL --disable-shared && make check`; pasan si `make check` sale 0 y su `test-suite.log` dice `# FAIL:  0` y `# ERROR: 0`).
- **Csmith** (commit fijado): semillas 1..5000, `csmith --seed N --no-packed-struct -o p.c`, compilado con `$CINCEL -O1 -w -fpermissive -I<runtime>` y con `gcc -O0 -w -I<runtime>`; ejecución con 10 s de límite; compilación con 120 s. `mismatch` = ambas ejecuciones terminan bien y sus salidas difieren, o el binario de cincel muere y el de gcc no. `cincel_crash` = cincel no compila (señal, tiempo o código distinto de 0) un programa que gcc compiló. Tiempos agotados y fallas de gcc se cuentan aparte. Exigencia: `mismatch=0` y `cincel_crash=0`.
- **YARPGen** (commit fijado): semillas 1..2000 con `yarpgen --seed=N --std=c --emit-align-attr=none --emit-pragmas=none -o <dir>`; se compilan `driver.c` y `func.c`; programas cuyo código generado supera 256 KiB se cuentan como `oversize` y no se compilan; cada proceso corre con `RLIMIT_AS` de 2 GiB y a lo sumo 6 en paralelo; mismas reglas de comparación. Exigencia: `mismatch=0` y `cincel_crash=0`.
- **Rendimiento**: media geométrica de `t_ejecución(cincel −O2) / t_ejecución(gcc −O0)` ≤ 1.00; media geométrica de `t_compilación(cincel −O2) / t_compilación(gcc −O0)` ≤ 1.00; instrucciones de speedtest1 `Ir(cincel) / Ir(gcc −O0)` ≤ 1.00.
- **Memoria**: ver 2.9.

## 8. Medición

- **Programas** (fijos): `speedtest1` (amalgamación de SQLite 3.54.1 más `test/speedtest1.c`; carga `--size 25 --memdb`), `lua` (fuentes de Lua 5.4.9 salvo `luac.c`, con `-DLUA_USE_POSIX`; carga `lua -e"_U=true" constructs.lua` en el directorio de pruebas oficial), `zlib` (fuentes de zlib 1.4 más `test/minigzip.c`; carga: comprimir con `-9` y descomprimir `sqlite3.c` de la amalgamación), `bzip2` (fuentes de bzip2 1.0.8; carga: `-9 -c` y `-d -c` sobre el mismo archivo), `cincel` (fuentes de cincel; carga: `cincel -O2 -S sqlite3.c -o /dev/null`).
- **Compiladores**: `cincel -O2`, `gcc -O0`, `gcc -O2`, `clang -O0`, `clang -O2`, `tcc`; sin `-std` y con las mismas definiciones por programa. No se incluyen `-O1`, `-Os` ni `-O3`, ni cproc, chibicc, slimcc, Kefir o CCC.
- **Magnitudes por celda**: `compile_s` (5 repeticiones del tiempo de pared de compilar cada unidad a objeto, sin enlazar), `run_s` (1 corrida de calentamiento descartada y 5 repeticiones, con `taskset -c 2`), `binary_bytes` (tamaño del ejecutable tras `strip --strip-all` de una copia), `compiler_maxrss_kib` (máximo del árbol de procesos del compilador, por `os.wait4`). Se publican mediana, mínimo y máximo.
- **Esquema** `cincel-measure/1`:

```json
{"schema": "cincel-measure/1",
 "machine": {"cpu": "...", "kernel": "...", "mem_kib": 0},
 "tools": {"cincel": "...", "gcc": "...", "clang": "...", "tcc": "...", "as": "...", "ld": "...", "glibc": "...", "valgrind": "...", "perf": "..."},
 "programs": ["speedtest1", "lua", "zlib", "bzip2", "cincel"],
 "compilers": ["cincel", "gcc-O0", "gcc-O2", "clang-O0", "clang-O2", "tcc"],
 "results": {"<programa>": {"<compilador>": {"compile_s": [0.0], "run_s": [0.0], "binary_bytes": 0, "compiler_maxrss_kib": 0, "binary": "build/measure/..."}}},
 "instructions": {"status": 0, "speedtest1": {"cincel": 0, "gcc-O0": 0}},
 "perf_cycles_u": {"status": 0, "speedtest1": {"cincel": 0, "gcc-O0": 0}}}
```

`status` vale 77 (con `reason`) si la herramienta falta o no tiene permiso; entonces no hay cifras en ese bloque.
- **Reporte de suites** `results/suites.json`, esquema `cincel-suites/1`, escrito por `make results` desde las salidas crudas de `build/verify/`:

```json
{"schema": "cincel-suites/1",
 "c_testsuite": {"total": 220, "pass": 0, "fail": 0, "skip": 0},
 "torture_execute": {"total": 1692, "pass": 0, "fail": 0, "skip": 0},
 "torture_compile": {"total": 2003, "pass": 0, "fail": 0, "crash": 0},
 "wacc": {"chapter": 20, "tests": 0, "failures": 0},
 "invalid": {"total": 692, "ok": 0},
 "csmith": {"seeds": 5000, "mismatch": 0, "cincel_crash": 0, "timeouts": 0, "gcc_fail": 0},
 "yarpgen": {"seeds": 2000, "mismatch": 0, "cincel_crash": 0, "oversize": 0, "timeouts": 0, "gcc_fail": 0},
 "projects": {"sqlite": "PASS", "lua": "PASS", "zlib": "PASS", "bzip2": "PASS", "libpng": "PASS", "xz": "PASS", "pcre2": "PASS", "libyaml": "PASS"},
 "bootstrap": {"fixpoint": true, "stage2_sha256": {"gcc": "...", "clang": "...", "tcc": "..."}}}
```
- **Conclusión permitida**: tiempos de ejecución entre compiladores = *equivalente* (mismo programa fuente, misma entrada, misma máquina, diferencia real de velocidad); tiempos de compilación = *comparable* (cincel invoca `as`, tcc no); tamaño de binario y memoria del compilador = *comparable*. Ninguna cifra se extrapola a otra máquina.
- **Ruido sin sudo**: afinidad fija, repeticiones con mediana, cachegrind para la cifra repetible; no se cambia el gobernador de la CPU.

## 9. Hitos

- **K1 — compilador de punta a punta (-O0)**: hola mundo, interfaz tipo cc, macros predefinidas, writing-a-c-compiler-tests capítulos 1–18 con crédito extra, diagnósticos de `invalid_*`, c-testsuite, independencia y suite propia.
- **K2 — programas reales y auto-compilación**: torture execute y compile, SQLite, Lua, zlib, los cinco proyectos adicionales, punto fijo, compilación doble diversa, equivalencia de etapas, determinismo y sanitizadores.
- **K3 — optimizador, prueba diferencial y publicación**: writing-a-c-compiler-tests capítulo 20, Csmith, YARPGen, medición completa y umbrales de rendimiento y memoria, verificación sin red, README regenerable y rama publicada.

Los hitos son acumulativos: cerrar un K vuelve a exigir todo lo de los anteriores con el binario actual.

## 10. Decisiones cerradas

**D01 — Lenguaje de implementación.**
Decisión: C11 portable, sin extensiones GNU, compilable por gcc, clang, tcc y el propio cincel; los criterios de auto-compilación y compilación doble diversa se mantienen tal como están en la idea.
Razón: es la única opción que permite punto fijo y DDC con gcc, clang y tcc como raíces; Python u otro lenguaje los anularía.

**D02 — Forma y niveles de la IR.**
Decisión: dos niveles bajo el AST: IR de tres direcciones sobre grafo de bloques con registros virtuales tipados y ranuras de pila, convertida a SSA por promoción con `-O1`; y MIR x86-64 con registros virtuales antes de asignar registros (sección 4.2).
Razón: la IR con ranuras permite un `-O0` correcto y simple en K1 sin construir SSA, y la promoción a SSA en K3 añade las optimizaciones sin reescribir el frente.

**D03 — Optimizaciones, orden y niveles.**
Decisión: `-O0` sin optimizar; `-O1`, `-O2`, `-O3`, `-Os` y `-O` activan la misma tubería de la sección 4.3 (SSA, SCCP, copias, numeración local, código y almacenamientos muertos, coloreo de grafos con coalescencia, mirilla); sin inlining ni optimización de bucles.
Razón: la asignación de registros y la propagación de constantes dan casi toda la ganancia frente a gcc -O0, y el coloreo con coalescencia es lo que exigen las pruebas de asignación de registros del capítulo 20.

**D04 — Ensamblador, enlazador y formato de salida.**
Decisión: texto de ensamblador AT&T para GNU `as` y `ld` del sistema, invocados directamente por `PATH`, sin pasar por el driver de gcc ni usar `crtbegin.o`, `crtend.o` o `libgcc`.
Razón: Kefir, slimcc y chibicc usan `as` y `ld` del sistema y se aceptan como independientes; la crítica pública a CCC fue depender del driver de GCC, cosa que aquí no ocurre (enlace directo comprobado en esta máquina).

**D05 — Libc y localización de cabeceras.**
Decisión: glibc del sistema; cabeceras independientes de la libc incrustadas en el binario y rutas estándar FHS y multiarch probadas en orden (sección 2.3); `crt1.o` buscado en la lista fija de directorios estándar.
Razón: CCC falló un hola mundo por rutas de cabeceras de GCC fijadas; las cabeceras incrustadas no dependen de ninguna versión de compilador ni de la ruta de instalación, y la misma lista sirve en Arch y en Ubuntu (CI).

**D06 — Partes opcionales de C11 y extensiones GNU.**
Decisión: VLA sí, `_Thread_local` sí, `_Complex` y `_Atomic` no; no se define `__GNUC__`; se implementa la sintaxis GNU mínima de la sección 2.1 y los builtins de la sección 2.6.
Razón: la glibc tiene caminos completos para compiladores que no son GNU (comprobado en `sys/cdefs.h`, `math.h` y `limits.h`), así que sus cabeceras no exigen extensiones; la sintaxis GNU elegida es la que usan c-testsuite, torture y los proyectos fijados sin pasar por `__GNUC__`.

**D07 — Orden de fases e hitos.**
Decisión: tres K (sección 9): K1 compilador de punta a punta con c-testsuite y writing-a-c-compiler-tests como hitos; K2 programas reales, torture y auto-compilación; K3 optimizador, prueba diferencial y publicación.
Razón: cada K deja algo usable y medible; la auto-compilación va en K2 porque solo exige corrección, y la prueba diferencial va en K3 para cubrir el optimizador.

**D08 — Umbrales numéricos.**
Decisión: los de la sección 7 (c-testsuite ≥ 213/220; torture execute ≥ 0.90 con S ≤ 300; torture compile ≥ 0.80 y crash = 0; Csmith 5000 semillas; YARPGen 2000 semillas, 256 KiB, 2 GiB por proceso, 6 en paralelo; razones de ejecución, compilación e instrucciones ≤ 1.00 frente a gcc -O0; memoria ≤ 1024 MiB; 10 s por ejecución y 60 o 120 s por compilación).
Razón: en c-testsuite, 7 de las 220 pruebas usan construcciones que C11 prohíbe por restricción o sintaxis (puntero a función a `void *` sin cast, `const void *` a `void *`, `enum` antes de su definición, `?:` con un solo operando `void`, estructura vacía) y la sección 2.5 obliga a rechazarlas, así que 213 es el máximo compatible con ella; Kefir, tras años, compila el 84 % de torture con extensiones GNU incluidas, así que 0.90 de lo no omitido y 0.80 de compile son exigentes pero alcanzables; gcc -O0 usa 315 MB y 3.18 s con la amalgamación en esta máquina, y 1024 MiB deja margen sin permitir derroche; con 12 hilos, 5000 y 2000 semillas caben en una corrida razonable; 2 GiB × 6 = 12 GiB queda bajo 14 GiB.

**D09 — Versiones fijadas.**
Decisión: GCC 16.2.0 (torture), c-testsuite `5c7275656d751de0e68b2d340a95b5681858ed07`, writing-a-c-compiler-tests `ae12014d2dec14488f3f80d14df4b6d8e4634d7d`, SQLite 3.54.1, Lua 5.4.9, zlib 1.4, Csmith `0cdc710315cfee9035e22ef4363ca479270d1934`, YARPGen `95bbeab657f1dbcbc37d3b55c6f06455aed02b54`; huellas en `vault/RESEARCH.md`.
Razón: son las últimas versiones publicadas el 6 de diciembre de 2026, descargadas y comprobadas contra las huellas oficiales donde existen.

**D10 — Proyectos reales adicionales.**
Decisión: cinco: bzip2 1.0.8, libpng 1.6.59, xz 5.8.5, pcre2 10.49 y libyaml 0.2.5.
Razón: los cinco están en la lista de CI de slimcc (libpng también en chibicc) y su suite pasó sin red con gcc en esta máquina (4 s, 34 s, 19 s, 17 s y 6 s); no necesitan Tcl, cmake ni servicios, y no tocan DNS, búsqueda de texto ni SAT.

**D11 — Programas de rendimiento, niveles y comparación.**
Decisión: los cinco programas y seis configuraciones de la sección 8; sin `-O1`, `-Os` ni `-O3`; sin cproc, chibicc, slimcc, Kefir ni CCC.
Razón: -O0 y -O2 son los dos extremos que la gente reconoce; los otros compiladores chicos no están en los repositorios oficiales de Arch y construirlos agrega dependencias sin cambiar la pregunta.

**D12 — Herramientas de medición y control de ruido.**
Decisión: arnés propio en Python (`time.perf_counter`, `os.wait4` para memoria), 5 repeticiones con mediana y calentamiento, `taskset -c 2`, cachegrind para instrucciones, `perf stat -e cycles:u` opcional; sin cambios de gobernador.
Razón: SQLite documenta que cachegrind repite a 7 o más dígitos frente a uno del reloj; `perf_event_paranoid` vale 2 en esta máquina, que permite contar en espacio de usuario sin sudo; hyperfine no hace falta.

**D13 — Licencia.**
Decisión: MIT.
Razón: permite publicar el código y los resultados de suites de terceros sin restricciones y es compatible con las licencias de las suites usadas (MIT, GPL de los archivos de GCC que solo se ejecutan, dominio público de SQLite).

**D14 — Hueco: tamaño de las suites.**
Decisión: se fijan los conteos medidos: c-testsuite 220 pruebas (218 `portable`, 2.9 MB); GCC 16.2.0 `compile` 2003, `execute` 1692 y `execute/ieee` 69 archivos (16 MB el directorio `gcc.c-torture`); 692 programas en `invalid_*` de writing-a-c-compiler-tests (7.3 MB el repositorio).
Razón: son conteos hechos sobre las revisiones fijadas; los umbrales de la sección 7 se calculan sobre ellos.

**D15 — Hueco: aparecer en c-testsuite.github.io y en Compiler Explorer.**
Decisión: K3 deja en el repositorio el runner y el archivo de omisiones listos para proponerse por *pull request* a `runners/single-exec/` de c-testsuite, y el texto de la solicitud de compilador para Compiler Explorer; enviarlos lo hace César con su cuenta de GitHub, fuera de los K.
Razón: el proceso y las reglas de edad no se encontraron publicados; GitHub exige cuenta propia, y la aceptación depende de terceros y no se puede comprobar con un comando.

**D16 — Hueco: interfaz de `test_compiler`.**
Decisión: se usa la envoltura `scripts/wacc/cincel-wacc` de la sección 6.
Razón: leído en `test_framework/basic.py` de la revisión fijada: invoca `cc [opciones] [--etapa | -c | -S | -lm] archivo.c`, espera el ejecutable `archivo` sin extensión junto al fuente, valida que un programa inválido no deje `.s` ni ejecutable, y en los capítulos 19 y 20 pasa banderas de optimización y analiza la salida `-S` contando accesos a la pila por `%rbp`.

**D17 — Hueco: duración y memoria de SQLite y de los proyectos.**
Decisión: proyectos medidos con gcc en esta máquina (sección D10; Lua `all.lua` 0.7 s; zlib `make test` en segundos); la suite de SQLite se corre en modo `veryquick` y su duración y memoria se registran por primera vez al cerrar K2.
Razón: Tcl no está instalado, así que `testfixture` no se pudo construir en K0; se pide su instalación a César.

**D18 — Hueco: cifras modernas de rendimiento.**
Decisión: la línea base se mide en esta máquina y no se toman cifras ajenas: con la amalgamación de SQLite 3.54.1, gcc -O0 compila en 3.18 s y 315 MB, gcc -O2 en 24.32 s y 375 MB, clang -O0 en 1.51 s y 189 MB; speedtest1 `--size 25 --memdb` tarda 1.62 s con gcc -O0 y 0.49 s con gcc -O2. Los resultados de CCC en c-testsuite y torture no se publicaron y no se comparan.
Razón: las cifras publicadas de tcc, chibicc y CCC son antiguas o anecdóticas; solo las mediciones en el mismo 5600G permiten conclusiones.

**D19 — Hueco: paquetes de Arch y espacios de nombres.**
Decisión: paquetes `tcc` 0.9.27.r1337, `valgrind` 3.25.1, `tcl` 8.6.16, `cmake` 4.5.1 y `perf` 7.3.6 (repositorio extra; `clang` 23.1.5 ya instalado); `unshare -rn` funciona sin privilegios en el kernel 7.3.4; `perf_event_paranoid` = 2.
Razón: consultado con `pacman -Si` y ejecutado en esta máquina; los cinco paquetes faltan y su instalación requiere sudo (acción de César).

**D20 — Hueco: línea final de la suite de Lua.**
Decisión: `final OK !!!`.
Razón: está en la línea 284 de `all.lua` de lua-5.4.9-tests y apareció al correr la suite con un Lua construido por gcc dentro de `unshare -rn`.

**D21 — Construcción de Csmith y YARPGen.**
Decisión: se construyen desde sus commits fijados con cmake en `build/tools/`; Csmith con `--no-packed-struct`, YARPGen con `--std=c --emit-align-attr=none --emit-pragmas=none`.
Razón: los paquetes existen solo en AUR; con cmake del repositorio oficial la construcción es reproducible; `#pragma pack` y atributos de alineación de arreglos quedan fuera de la sección 2.1.

**D22 — Nivel de optimización de las suites.**
Decisión: c-testsuite, torture, Csmith y YARPGen compilan con `-O1`; writing-a-c-compiler-tests usa `-O0` salvo cuando la suite pide optimizar; las pruebas propias corren con ambos.
Razón: así las suites ejercitan el código que se mide; hasta K3, `-O1` produce lo mismo que `-O0`, y los hitos acumulativos vuelven a correr todo con el optimizador.

**D23 — Código independiente de posición siempre.**
Decisión: el código generado es siempre PIC; el enlace por defecto produce un ejecutable no PIE, y `-pie` y `-shared` se aceptan.
Razón: un solo modo de direccionamiento sirve para ejecutables, PIE y bibliotecas compartidas (zlib construye `libz.so` en `make test`) y reduce casos en el generador.

**D24 — Identificación de objetos.**
Decisión: cada objeto lleva `.ident "cincel <versión>"`.
Razón: permite comprobar desde los bytes de cada `.o` qué compilador lo produjo, sin creer en registros de construcción.

**D25 — Determinismo de fecha y hora.**
Decisión: `__DATE__` y `__TIME__` vienen de `SOURCE_DATE_EPOCH` o valen la época 0.
Razón: el determinismo byte a byte y el punto fijo no pueden depender de la hora de compilación; C11 permite valores definidos por la implementación cuando la fecha no está disponible.

**D26 — Publicación de resultados.**
Decisión: el último mini sprint de K3 ejecuta `make results` y versiona `results/` y el README regenerado; esa ejecución es el entregable del mini sprint.
Razón: las cifras publicadas tienen que salir de una medición en la máquina de César y quedar en el historial, y el README regenerable exige que la fuente de la tabla esté versionada.

**D27 — Caché de terceros.**
Decisión: `.cache/` dentro del repositorio, ignorada por git, poblada solo por `make fetch` desde `scripts/thirdparty.json`.
Razón: todo queda local y reproducible, y la verificación sin red solo necesita que la caché exista.

**D28 — Libtool y bibliotecas compartidas de terceros.**
Decisión: los proyectos con libtool se configuran con `--disable-shared`.
Razón: libtool no conoce a cincel y deja vacías sus banderas de PIC; slimcc lo resuelve parcheando `configure`, cosa que aquí está prohibida, y una opción de `configure` no es un parche.

**D29 — Política de diagnósticos.**
Decisión: toda violación de restricción o de sintaxis de C11 es error por defecto; `-fpermissive` y los modos C89 la bajan a aviso solo para declaración implícita, `int` implícito, punteros incompatibles (en asignación y en comparación de punteros de tipos distintos) y entero-puntero, y `-fpermissive` además para un `;` suelto en ámbito de archivo (secciones 2.4 y 2.5). Csmith se compila con `-fpermissive` (sección 7).
Razón: el criterio de diagnósticos exige rechazar los 692 programas inválidos sin opciones especiales, y la regla del estándar (no la de `-pedantic`) no rechaza construcciones válidas que usan SQLite y otros proyectos. El código de Csmith compara punteros de tipos distintos y asigna entre punteros incompatibles, que gcc solo avisa; compilarlo con `-fpermissive` hace compatibles `cincel_crash=0` y esta política sin tocar el comportamiento por defecto.

## 11. Contradicciones resueltas

- La idea escribe `make test CC=cincel` para zlib, pero zlib 1.4 necesita `./configure` antes; se usa `CC=cincel ./configure && make test` (equivalente, sin cambios al código).
- La idea pide `--chapter 20` de writing-a-c-compiler-tests, que exige optimizaciones y asignación de registros; ese criterio cierra en K3 y K1 se mide con `--chapter 18 --extra-credit`.
- El umbral original de c-testsuite (215 de 220) era inviable con la sección 2.5, que obliga a rechazar 7 pruebas; se bajó a 213 de 220 (sección 7 y D08) en vez de convertir esas extensiones de gcc en avisos, porque eso contradiría los programas de `invalid_*`, que exigen rechazar, entre otras, la estructura sin miembros.
- La idea habla de 14 GiB de RAM y el entorno de 16 GB: `free` reporta 14 GiB utilizables; vale el límite de 14 GiB.
- Con la regla de la sección 2.5 y sin modificar SQLite (sección 5), `testfixture` no compila: tiene una función pasada como `void *` sin *cast* (`MFUNCTION` de `func.c` y el código md5 de las pruebas en Tcl), un `struct dirent *` asignado desde `readdir64` y un `;` suelto en ámbito de archivo (`ext/misc/base64.c`, `base85.c` y `basexx.c`), y `tclConfig.sh` le pasa `-I/usr/include`. Se resolvió así: `-fpermissive` también baja a aviso el `;` suelto en ámbito de archivo (2.4, 2.5 y D29), `scripts/sqlite.sh` construye con `make CFLAGS='-O2 -fpermissive'` (sección 6) y un `-I` que nombra un directorio del sistema se ignora como en gcc (2.3). Sin opciones, la regla de diagnósticos no cambia, así que el criterio de los 692 programas de `invalid_*` sigue intacto.
- Con la regla de la sección 2.5 y D29, cincel rechazaba 4103 de las 5000 semillas de Csmith (3601 por comparar punteros de tipos distintos y 502 por asignar o pasar punteros incompatibles), que gcc solo avisa, mientras la sección 7 exigía `cincel_crash=0` compilando con `-O1 -w`. César autorizó cambiar el ancla y se resolvió así: Csmith se compila con `-fpermissive` (secciones 6 y 7) y `-fpermissive` baja a aviso también la comparación de punteros de tipos distintos (2.4, 2.5 y D29). Sin opciones, la regla de diagnósticos no cambia y el criterio de los 692 programas de `invalid_*` sigue intacto.
