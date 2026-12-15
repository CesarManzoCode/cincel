# cincel

Compilador de C11 propio, escrito desde cero en C11, que genera código x86-64 para Linux (ABI System V), compila programas reales sin parches con las cabeceras y la libc del sistema y se compila a sí mismo. Sus cifras salen solo de material de terceros con versión fijada: c-testsuite, la suite torture de GCC, la suite de *Writing a C Compiler*, prueba diferencial con Csmith y YARPGen, las suites de SQLite, Lua, zlib y cinco proyectos más, punto fijo de auto-compilación, compilación doble diversa desde gcc, clang y tcc, y una comparación de rendimiento frente a gcc, clang y tcc en la misma máquina.

Lo que cincel no demuestra está en [LIMITATIONS.md](LIMITATIONS.md). El contrato y las decisiones de diseño están en [vault/CONTRACT.md](vault/CONTRACT.md); las fuentes y versiones fijadas, en [vault/RESEARCH.md](vault/RESEARCH.md).

## Estado

| Fase | Contenido | Estado |
| --- | --- | --- |
| K0 | Fundación: contrato, investigación, plan | cerrada |
| K1 | Compilador de punta a punta (-O0), c-testsuite, writing-a-c-compiler-tests 1–18 | Cerrada |
| K2 | Programas reales, torture, auto-compilación, determinismo | pendiente |
| K3 | Optimizador, Csmith y YARPGen, medición y publicación | pendiente |

### Resultados de K1

Medidos en la verificación del cierre de K1 (registro en `vault/private/evidence/k1-acceptance.log`); todavía no son las cifras de `results/`, que se publican al cerrar K3:

- pruebas propias (`make check`, con `-pedantic -Wall -Wextra -Werror`): 998 aprobadas, 0 fallas, de 998;
- writing-a-c-compiler-tests, capítulos 1 a 18 con `--extra-credit`: 0 fallas;
- programas `invalid_*`: `INVALID total=692 ok=692`;
- c-testsuite: al menos 213 de 220 aprobadas; las otras siete se omiten con motivo en `scripts/c-testsuite/cincel.skip` (ver [LIMITATIONS.md](LIMITATIONS.md));
- independencia: `ldd` lista solo libc y su cargador, y cincel ejecuta solo `as` y `ld`.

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
make verify          # corre todas las suites sin red
make measure         # mide rendimiento en esta máquina
make results         # verify + measure, copia a results/ y regenera la tabla de abajo
```

## Resultados

Medidos en un AMD Ryzen 5 5600G (6 núcleos, 12 hilos, 14 GiB) con Arch Linux. La tabla se regenera desde `results/` con `make readme`.

<!-- results:begin -->
Sin resultados todavía: se publican al cerrar K3.
<!-- results:end -->

## Licencia

MIT. Ver [LICENSE](LICENSE).
