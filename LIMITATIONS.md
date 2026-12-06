# Limitaciones de cincel

Fuente única de lo que cincel no hace o no demuestra. Ningún otro archivo repite esta lista.

## Lenguaje

- No implementa `_Complex` ni `_Atomic` (opcionales en C11; `__STDC_NO_COMPLEX__` y `__STDC_NO_ATOMICS__` valen 1).
- No implementa ensamblador en línea, funciones anidadas, etiquetas como valores, tipos vectoriales, `__int128`, tipos `_FloatN`, `__builtin_apply` ni `#pragma pack`.
- No define `__GNUC__`: los programas que esconden código detrás de esa macro toman su camino portable.
- `__DATE__` y `__TIME__` valen la época 0 salvo que se defina `SOURCE_DATE_EPOCH`.

## Plataforma y cadena

- Solo x86-64 Linux con glibc y la ABI System V. No hay otras arquitecturas, sistemas ni libc.
- Ensambla y enlaza con GNU `as` y `ld` del sistema: no tiene ensamblador ni enlazador propios.
- No enlaza estáticamente (`-static` se rechaza): la `libc.a` de glibc necesita `libgcc`, que cincel no usa.
- No emite información de depuración (`-g` se acepta y se ignora).

## Optimización

- Sin inlining, optimización de bucles ni vectorización. La comparación de rendimiento no busca paridad con gcc -O2 ni clang -O2.

## Verificación

- Los resultados de rendimiento valen solo para el 5600G donde se midieron; no se extrapolan.
- La suite `gcc.c-torture/execute/ieee` no se corre; de `gcc.c-torture/execute` se omiten, con motivo publicado, las pruebas que usan extensiones fuera de alcance.
- SQLite se prueba en el modo `veryquick` de `testrunner.tcl`, no en `full` ni `all`.
- Los proyectos con libtool se construyen con `--disable-shared`.
- La compilación doble diversa necesita clang y tcc instalados; sin ellos, esa variante no se comprueba.
- La comparación no incluye cproc, chibicc, slimcc, Kefir ni CCC.
- La propuesta del runner a c-testsuite y la solicitud de inclusión en Compiler Explorer dependen de terceros y no se comprueban con ningún comando.
