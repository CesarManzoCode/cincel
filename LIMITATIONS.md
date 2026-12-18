# Limitaciones de cincel

Fuente única de lo que cincel no hace o no demuestra. Ningún otro archivo repite esta lista.

## Lenguaje

- No implementa `_Complex` ni `_Atomic` (opcionales en C11; `__STDC_NO_COMPLEX__` y `__STDC_NO_ATOMICS__` valen 1).
- No implementa ensamblador en línea, funciones anidadas, etiquetas como valores, tipos vectoriales, `__int128`, tipos `_FloatN`, `__builtin_apply` ni `#pragma pack`.
- No define `__GNUC__`: los programas que esconden código detrás de esa macro toman su camino portable.
- `__DATE__` y `__TIME__` valen la época 0 salvo que se defina `SOURCE_DATE_EPOCH`.
- Las violaciones de restricción de C11 en declaraciones son errores aunque gcc las acepte como extensión: enumeradores fuera del rango de `int`, `enum etiqueta` antes de su definición, arreglos de tamaño cero, una estructura con miembro de arreglo flexible dentro de otra estructura o de un arreglo, estructuras sin miembros con nombre, `{}` vacío y constantes decimales que no caben en `long long`. Código de terceros que dependa de esas extensiones no compila.
- Las violaciones de restricción de C11 en expresiones, sentencias e inicializadores también son errores aunque gcc solo avise: `return` con una expresión (aunque sea `void`) en una función que devuelve `void`, `?:` entre `void *` y un puntero a función, e inicializar un miembro de arreglo flexible. Código de terceros que dependa de eso no compila.
- Otras violaciones de restricción que gcc solo avisa también son errores: convertir sin *cast* entre un puntero a función y `void *` (en asignación, inicialización, argumento o `return`; C11 6.5.16.1p1), asignar un puntero a un tipo calificado a uno que pierde el calificador (por ejemplo, `const void *` a `void *`; C11 6.5.16.1p1) y un `?:` con un solo operando `void` (C11 6.5.15p3), aunque ese operando sea una expresión-sentencia. Código de terceros que dependa de eso no compila.
- Un inicializador que reemplaza solo una parte de una estructura o unión ya inicializada con una sola expresión (por ejemplo `{ .s = otra, .s.x = 1 }`) se rechaza aunque C11 lo permite.
- Un objeto con duración estática no acepta como inicializador un literal compuesto de estructura (`static struct s x = (struct s){1};`), que gcc admite como extensión; la dirección de un literal compuesto de ámbito de archivo sí es constante.
- `-fpermissive` no baja a aviso la pérdida de calificadores entre punteros (por ejemplo, de `const char *` a `char *`): sigue siendo error.
- `-fpermissive` también baja a aviso un `;` suelto en ámbito de archivo, que es error de sintaxis en C11 (6.9p1) y sigue siéndolo sin esa opción. La sección 2.4 del contrato solo nombra la declaración implícita y el `int` implícito para `-fpermissive` (y la 2.5, los punteros incompatibles y la conversión entre entero y puntero); esta ampliación existe porque las fuentes de `testfixture` de SQLite la necesitan (ver «Verificación») y César la confirmó en el contrato (secciones 2.4, 2.5 y D29).
- De los atributos solo actúan `aligned`, `packed`, `noreturn`, `weak`, `alias`, `section`, `visibility`, `constructor`, `destructor`, `used` y `unused`; los demás se analizan y se ignoran, entre ellos `mode` y `vector_size`, que en gcc cambian el tipo declarado.
- Las etiquetas `__asm__("nombre")` en variables locales automáticas se rechazan: en gcc declaran variables de registro, que pertenecen al ensamblador en línea.
- El analizador descarta los `#pragma` (incluidos `#pragma STDC ...`).
- Un campo de bits de una estructura empaquetada que ocupa más de 8 bytes (un `long long` de más de 56 bits que no empieza en el borde de un byte) se rechaza con un error.
- El tamaño de un arreglo de longitud variable escrito en un nombre de tipo de un *cast* o de `sizeof` (por ejemplo `(int (*)[n])p`) se evalúa cada vez que se usa el tipo, no una sola vez donde aparece el nombre de tipo; si `n` cambia entre el *cast* y la aritmética de punteros, el resultado difiere del que pide C11 6.7.6.2p2. Los tamaños de declaraciones, `typedef` y parámetros sí se evalúan una vez en su declarador.
- Las llamadas a una función llamada `alloca` o `__builtin_alloca` con un argumento se compilan como reserva de pila en el marco, aunque el programa defina su propia función con ese nombre.
- Una etiqueta `case` o `default` dentro de una expresión-sentencia `({ ... })` del cuerpo de un `switch` no se admite (error interno).
- En datos estáticos, un NaN de `long double` se escribe como el NaN silencioso canónico: se pierden su signo y su carga útil.
- Una cadena de más de 20000 operaciones encadenadas en una expresión (`a + b + c ...`, operandos de coma, accesos `->`, subíndices o llamadas seguidas; `MAX_CHAIN_HEIGHT` en `src/parse.h`) es un error, igual que un anidamiento de más de 512 niveles (`MAX_PARSE_DEPTH`), que incluye las etiquetas seguidas: un `switch` con más de 512 etiquetas `case` en fila sobre una misma sentencia no compila, aunque C11 pide admitir al menos 1023 por `switch`. Al arrancar, cincel sube el límite blando de pila a 256 MiB (o al duro, si es menor) para esas cotas.
- Los builtins de la forma `__builtin_<función>` para funciones de la libc y de libm fuera de la lista de la sección 2.6 (por ejemplo `strchr`, `sprintf`, `pow`) se compilan como llamada a la función; el programa enlaza `-lm` para los de libm. No existen `__builtin_*_chk`, `__builtin_va_arg_pack`, `__builtin_stack_save` ni `__builtin_stack_restore`. `__builtin_add_overflow_p` y sus variantes no se admiten fuera de una función.

## Preprocesador

- No implementa `__VA_OPT__`, `#assert`, `#unassert` ni los operadores `__has_attribute`, `__has_builtin`, `__has_c_attribute` y `__has_extension`; como no están definidos, las cabeceras que preguntan por ellos con `defined` toman su camino alternativo.
- `-E` no conserva comentarios ni sangría; no existen `-C`, `-CC`, `-P`, `-dM`, `-dD` ni `-MG`.
- Un identificador escrito con nombres de carácter universal (`é`) sale en UTF-8 en `-E` y en el operador `#`.
- La redefinición incompatible de una macro, los tokens sobrantes tras `#else`, `#endif`, `#undef` o `#include`, y una macro de objeto sin espacio tras su nombre son errores, porque C11 los prohíbe; gcc solo avisa, así que código de terceros que dependa de ese aviso no compila.
- Las definiciones de `__attribute__` y `__extension__` hechas en cabeceras del sistema se ignoran: sin `__GNUC__`, `<sys/cdefs.h>` de la glibc las define vacías, lo que borraría los atributos del programa y de las propias cabeceras (por ejemplo, el `packed` de `struct epoll_event`). Un programa que las defina en sus propios archivos sí las anula. Con eso, los atributos de las cabeceras que cincel no implementa, como `vector_size` y `mode`, llegan al analizador y se ignoran (ver «Lenguaje»).
- `#ident` y `#sccs` se aceptan y se descartan; en archivos `.S`, las líneas `# texto` que no son directivas se descartan como comentarios.
- Un directorio `-I` que es también un directorio del sistema (`/usr/local/include`, `/usr/include/x86_64-linux-gnu` o `/usr/include`, salvo con `-nostdinc`, o uno dado con `-isystem`) no se busca en la posición de `-I`: conserva su lugar y su condición de directorio del sistema, como en gcc. El orden literal de la sección 2.3 del contrato pondría la glibc antes de las cabeceras incrustadas y haría de `<sys/cdefs.h>` una cabecera del programa, cuya definición vacía de `__attribute__` borraría atributos como el `packed` de `struct epoll_event`; `tclConfig.sh` pasa `-I/usr/include` a `testfixture` de SQLite. César confirmó este trato en la sección 2.3 del contrato.

## Plataforma y cadena

- Solo x86-64 Linux con glibc y la ABI System V. No hay otras arquitecturas, sistemas ni libc.
- Ensambla y enlaza con GNU `as` y `ld` del sistema: no tiene ensamblador ni enlazador propios.
- No enlaza estáticamente (`-static` se rechaza): la `libc.a` de glibc necesita `libgcc`, que cincel no usa.
- No emite información de depuración (`-g` se acepta y se ignora).
- `_Thread_local` usa el modelo *local-exec* para los objetos definidos en la propia unidad, como fija el contrato: un objeto así no puede ir en una biblioteca compartida (`-shared`), porque `ld` rechaza la reubicación `@TPOFF` fuera de un ejecutable. Los objetos de otra unidad usan *initial-exec*, que en una biblioteca cargada con `dlopen` después del arranque puede fallar si no queda espacio de TLS estático.
- La conversión de `unsigned long` a `float`, `double` o `long double` pasa por el x87 y supone la precisión extendida con que Linux arranca los procesos: un programa que baje el control de precisión del x87 obtiene ahí un doble redondeo. La aritmética de `long double` también depende de ese control, igual que con gcc.

## Optimización

- Sin inlining, optimización de bucles ni vectorización. La comparación de rendimiento no busca paridad con gcc -O2 ni clang -O2.

## Verificación

- Los resultados de rendimiento valen solo para el 5600G donde se midieron; no se extrapolan.
- En c-testsuite, siete pruebas (00095, 00144, 00170, 00209, 00210, 00213 y 00216) usan construcciones que C11 prohíbe por restricción o por sintaxis y que gcc acepta como extensión. cincel las rechaza, como pide la sección 2.5 del contrato, y esas pruebas van en `cincel.skip` con su motivo. El umbral original de la sección 7 (215 de 220) era inviable con esa regla; el contrato lo bajó a 213 de 220, el máximo alcanzable.
- cincel no evalúa en compilación las funciones de `<math.h>`, como hace gcc con `sin(2)`, y la glibc las tiene en `libm`. Por eso el runner de c-testsuite enlaza con `-lm` (prueba 00174), como admite la sección 6 del contrato.
- La suite `gcc.c-torture/execute/ieee` no se corre; de `gcc.c-torture/execute` se omiten, con motivo publicado, las pruebas que usan extensiones fuera de alcance.
- La clasificación de omisiones de `scripts/torture.py` lee el fuente con patrones, no con el analizador de cincel: una función anidada cuyo tipo de retorno es un `typedef` o que no está sangrada, y el atributo escrito `__mode__`, no se reconocen como construcciones fuera de alcance y esas pruebas cuentan como fallas. Los `dg-skip-if` se evalúan para `x86_64-pc-linux-gnu` con `-O1 -w`; un objetivo efectivo desconocido cuenta como no disponible (`target-specific`).
- `scripts/sanitize.sh` dirige los informes de los sanitizadores a `build/verify/sanitize/` (`log_path`) además de buscar en la salida de error, y su corrida de c-testsuite reescribe `build/verify/c-testsuite.tap` y `build/c-testsuite/` con los resultados del binario sanitizado.
- SQLite se prueba en el modo `veryquick` de `testrunner.tcl`, no en `full` ni `all`.
- `scripts/sqlite.sh` construye `testfixture` y `sqlite3` con `make CFLAGS='-O2 -fpermissive'`. Sus fuentes tienen violaciones de restricción o de sintaxis de C11 que gcc solo avisa y que cincel rechaza sin `-fpermissive`: una función convertida a `void *` sin *cast* (la tabla `MFUNCTION` de `func.c`, que la configuración por defecto activa con `SQLITE_ENABLE_MATH_FUNCTIONS`, y `src/test_md5.c`), `struct dirent *` asignado desde `readdir64` (`src/test_fs.c` y `ext/misc/fileio.c`: sin `__GNUC__`, la glibc renombra `readdir` con una macro y no con `__REDIRECT`) y un `;` suelto en ámbito de archivo (`ext/misc/base64.c`, `base85.c` y `basexx.c`, tras `SQLITE_EXTENSION_INIT1`, que ahí se expande a nada). Con la regla de la sección 2.5 del contrato y sin modificar a SQLite (sección 5), `testfixture` no compila sin esa opción; César confirmó esa opción en la fila de `sqlite.sh` de la sección 6 del contrato. `configure` corre con las opciones por defecto de cincel. Es un hallazgo de lectura y de los diagnósticos de gcc sobre las fuentes generadas; ni la construcción con cincel ni la suite se han corrido todavía.
- Los programas auxiliares que la construcción de SQLite ejecuta en esta máquina (`jimsh0`, `lemon`, `mkkeywordhash`, `mksourceid`, `src-verify`) los compila el compilador de construcción que elige `configure` (`cc`), no cincel; `testfixture`, `sqlite3` y todo el código de SQLite que se prueba los compila cincel.
- Los proyectos con libtool se construyen con `--disable-shared`.
- libtool no reconoce a cincel: además de dejar vacías sus banderas de PIC, deja vacío el prefijo con que pasa opciones al enlazador (`wl`), así que una opción como `--export-dynamic` o `-rpath` le llegaría a cincel sin `-Wl,` y sería un error. Con `--disable-shared`, los proyectos de la sección 7 no la pasan.
- El `configure` de zlib, para un compilador cuyo `-v` no nombra a gcc ni a clang, toma su rama genérica y enlaza `libz.so` con la orden literal `cc -shared`, que es el gcc del sistema. `scripts/zlib.sh` le pasa a `configure` la variable `LDSHARED` (que `configure` lee del entorno) para que ese enlace también lo haga cincel, con el `soname` y el `--version-script` de la rama de Linux de zlib. La orden de la sección 6 del contrato, sin esa variable, enlaza la biblioteca compartida con gcc.
- libpng se enlaza con la zlib instalada en el sistema (`-lz`), no con una construida por cincel.
- `-Werror` se acepta y se ignora como las demás `-W...`: las pruebas de `configure` que detectan un aviso compilando con `-Werror` (por ejemplo, la de visibilidad de pcre2, que espera que `#warning` falle) concluyen que no hay aviso y toman su camino conservador.
- La compilación doble diversa necesita clang y tcc instalados; sin ellos, esa variante no se comprueba.
- La comparación no incluye cproc, chibicc, slimcc, Kefir ni CCC.
- La propuesta del runner a c-testsuite y la solicitud de inclusión en Compiler Explorer dependen de terceros y no se comprueban con ningún comando.
