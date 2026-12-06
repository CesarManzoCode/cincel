# Changelog

Cambios y decisiones de cincel por versión. Las decisiones completas están en `vault/CONTRACT.md`.

## [Sin publicar]

### Añadido

- Fundación del proyecto: contrato con 29 decisiones cerradas, investigación con versiones fijadas de todo el material de terceros, licencia MIT, CI que corre `make check`.
- Construcción real con `make`, `make check` y `make fetch`; utilidades comunes (arenas, vectores, cadenas, internado, tabla hash ordenada, diagnósticos); driver tipo `cc` que ya ensambla y enlaza entradas `.s` y `.o` con `as`, `ld` y la glibc; las siete cabeceras incrustadas; descarga verificada del material de terceros; corredor de pruebas `tests/run.py` y pruebas del driver. La compilación de C todavía termina con error interno.

### Decisiones

- cincel se escribe en C11 portable para poder compilarse a sí mismo y comprobarse con compilación doble diversa desde gcc, clang y tcc.
- Ensambla y enlaza con GNU `as` y `ld` del sistema, invocados directamente, contra la glibc del sistema.
- C11 con VLA y `_Thread_local`; sin `_Complex`, `_Atomic` ni `__GNUC__`.
- Dos niveles de representación intermedia; `-O1` y superiores activan SSA, propagación de constantes, numeración de valores, eliminación de código muerto y asignación de registros por coloreo de grafos.
