# Changelog

Cambios y decisiones de cincel por versión. Las decisiones completas están en `vault/CONTRACT.md`.

## [Sin publicar]

### Añadido

- Fundación del proyecto: contrato con 29 decisiones cerradas, investigación con versiones fijadas de todo el material de terceros, licencia MIT, CI que corre `make check`.
- Construcción real con `make`, `make check` y `make fetch`; utilidades comunes (arenas, vectores, cadenas, internado, tabla hash ordenada, diagnósticos); driver tipo `cc` que ya ensambla y enlaza entradas `.s` y `.o` con `as`, `ld` y la glibc; las siete cabeceras incrustadas; descarga verificada del material de terceros; corredor de pruebas `tests/run.py` y pruebas del driver. La compilación de C todavía termina con error interno.
- Analizador léxico (`src/lex.c`: trigrafos, empalme de líneas, comentarios, dígrafos, nombres de carácter universal, pp-numbers, literales con prefijos y posiciones exactas) y preprocesador C11 (`src/pp.c`: todas las directivas, expansión con conjuntos de ocultación, aritmética de `#if` en `intmax_t`/`uintmax_t`, `__has_include`, macros predefinidas, `#pragma once`, `_Pragma`, búsqueda de cabeceras y preinclusión de `stdc-predef.h`). `-E` con marcadores de línea y dependencias `-M*`. Pruebas en `tests/driver/pp_*.sh` y `tests/err/pp_*.c`, escritas pero todavía sin correr.
- Sistema de tipos de C11 con la disposición de la ABI System V (`src/type.c`: tamaños y alineaciones, `long double` de 16 bytes, estructuras y uniones con miembros anónimos, campos de bits, arreglos flexibles, `_Alignas`, enumeraciones, VLA, compatibilidad y tipo compuesto) y analizador de declaraciones (`src/parse_decl.c`: especificadores en cualquier orden, declaradores arbitrarios, nombres de tipo, `typedef` con ámbitos, enlace y redeclaración, definiciones tentativas, definiciones K&R, `_Static_assert`, `__attribute__` y `__asm__`), con expresiones constantes, sentencias e inicializadores tal como se escriben (`src/parse.c`, `src/parse_expr.c`). Pruebas en `tests/c/decl_*.c` y `tests/err/decl_*.c`, escritas pero todavía sin correr.
- Semántica completa de expresiones, sentencias e inicializadores: restricciones de la asignación compuesta, de `return` (conversión como por asignación) y de valores de tipo incompleto; saltos de `goto` y `switch` hacia el ámbito de un tipo variablemente modificado; evaluador de expresiones constantes aritméticas y de dirección (`src/const.c`) con plegado de coma flotante exacto en la precisión de cada tipo y constantes flotantes convertidas con `strtof`/`strtod`/`strtold` (`1e10000` es infinito y `0.0f/0.0f` es NaN); inicializadores (`src/init.c`) con elisión de llaves, designadores anidados y rangos, cadenas para arreglos de `char`/`wchar_t`/`char16_t`/`char32_t`, uniones y constantes obligatorias para duración estática, distribuidos sobre el objeto como lista de elementos. Pruebas en `tests/c/expr_*.c`, `tests/c/init_*.c`, `tests/c/stmt_*.c`, `tests/c/const_folding.c` y `tests/err/{expr,stmt,init}_*.c`, escritas pero todavía sin correr.

### Decisiones

- cincel se escribe en C11 portable para poder compilarse a sí mismo y comprobarse con compilación doble diversa desde gcc, clang y tcc.
- Ensambla y enlaza con GNU `as` y `ld` del sistema, invocados directamente, contra la glibc del sistema.
- C11 con VLA y `_Thread_local`; sin `_Complex`, `_Atomic` ni `__GNUC__`.
- Dos niveles de representación intermedia; `-O1` y superiores activan SSA, propagación de constantes, numeración de valores, eliminación de código muerto y asignación de registros por coloreo de grafos.
