#!/usr/bin/env python3
"""README results (vault/CONTRACT.md, sections 3, 6 and 8; decision D26).

    python3 scripts/readme.py [--results DIR] [--readme FILE]

Rewrites in README.md only what lies between `<!-- results:begin -->` and
`<!-- results:end -->`, from results/measure.json and results/suites.json:
the suites against their criteria, the real projects, the bootstrap and
the performance comparison (medians with minimum and maximum, ratios
against gcc -O0, binary sizes and compiler memory), each table with the
conclusion that section 8 allows. Deterministic: the same input gives the
same text, byte for byte; nothing depends on the date, the locale or the
order of the JSON keys.

Exit: 0 if the README was written, 1 if it has no markers or a results
file cannot be read.
"""

import argparse
import json
import math
import os
import statistics
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BEGIN = "<!-- results:begin -->"
END = "<!-- results:end -->"

PROGRAMS = ["speedtest1", "lua", "zlib", "bzip2", "cincel"]
COMPILERS = ["cincel", "gcc-O0", "gcc-O2", "clang-O0", "clang-O2", "tcc"]
LABELS = {"cincel": "cincel -O2", "gcc-O0": "gcc -O0", "gcc-O2": "gcc -O2",
          "clang-O0": "clang -O0", "clang-O2": "clang -O2", "tcc": "tcc"}
BASE = "gcc-O0"
DASH = "—"
NO_EXTRAPOLATION = "Ninguna cifra se extrapola a otra máquina."


# ------------------------------------------------------------------ formatting

def num(x):
    return isinstance(x, (int, float)) and not isinstance(x, bool) and math.isfinite(x)


def fmt(x, digits):
    return ("%." + str(digits) + "f") % x if num(x) else DASH


def fmt_int(x):
    return str(int(x)) if num(x) else DASH


def ratio(a, b):
    return a / b if num(a) and num(b) and b > 0 else None


def geomean(xs):
    xs = [x for x in xs if num(x) and x > 0]
    return statistics.geometric_mean(xs) if xs else None


def table(header, rows):
    lines = ["| " + " | ".join(header) + " |", "| " + " | ".join("---" for _ in header) + " |"]
    lines += ["| " + " | ".join(r) + " |" for r in rows]
    return "\n".join(lines)


def yes_no(ok):
    return DASH if ok is None else ("sí" if ok else "no")


def get(d, *keys):
    for k in keys:
        if not isinstance(d, dict):
            return None
        d = d.get(k)
    return d


# ------------------------------------------------------------------ suites

def suites_section(s):
    out = ["### Suites", ""]
    rows = []

    c = get(s, "c_testsuite") or {}
    ok = None
    if num(c.get("pass")) and num(c.get("total")):
        ok = c["total"] == 220 and c["pass"] >= 213
    rows.append(["c-testsuite",
                 "%s de %s aprobadas, %s fallas, %s omitidas" % (
                     fmt_int(c.get("pass")), fmt_int(c.get("total")), fmt_int(c.get("fail")),
                     fmt_int(c.get("skip"))),
                 "≥ 213 de 220 aprobadas", yes_no(ok)])

    e = get(s, "torture_execute") or {}
    ok, frac = None, None
    if all(num(e.get(k)) for k in ("total", "pass", "skip")) and e["total"] > e["skip"]:
        frac = e["pass"] / (e["total"] - e["skip"])
        ok = frac >= 0.90 and e["skip"] <= 300
    rows.append(["gcc.c-torture/execute (GCC 16.2.0)",
                 "%s pruebas: %s aprobadas, %s fallas, %s omitidas; P/(N−S) = %s" % (
                     fmt_int(e.get("total")), fmt_int(e.get("pass")),
                     fmt_int(e.get("fail")), fmt_int(e.get("skip")), fmt(frac, 3)),
                 "P/(N−S) ≥ 0.90 y S ≤ 300", yes_no(ok)])

    k = get(s, "torture_compile") or {}
    ok, frac = None, None
    if all(num(k.get(x)) for x in ("total", "pass", "crash")) and k["total"] > 0:
        frac = k["pass"] / k["total"]
        ok = k["crash"] == 0 and frac >= 0.80
    rows.append(["gcc.c-torture/compile (GCC 16.2.0)",
                 "%s pruebas: %s aprobadas, %s fallas, %s muertes; P/N = %s" % (
                     fmt_int(k.get("total")), fmt_int(k.get("pass")),
                     fmt_int(k.get("fail")), fmt_int(k.get("crash")), fmt(frac, 3)),
                 "crash = 0 y P/N ≥ 0.80", yes_no(ok)])

    w = get(s, "wacc") or {}
    ok = (w.get("failures") == 0 and num(w.get("tests")) and w["tests"] > 0) if num(w.get("failures")) else None
    rows.append(["writing-a-c-compiler-tests, capítulo %s" % fmt_int(w.get("chapter")),
                 "%s pruebas, %s fallas" % (fmt_int(w.get("tests")), fmt_int(w.get("failures"))),
                 "0 fallas", yes_no(ok)])

    i = get(s, "invalid") or {}
    ok = (i["ok"] == i["total"] == 692) if num(i.get("ok")) and num(i.get("total")) else None
    rows.append(["programas `invalid_*`",
                 "%s de %s rechazados" % (fmt_int(i.get("ok")), fmt_int(i.get("total"))),
                 "los 692 rechazados", yes_no(ok)])

    for key, name, extra in (("csmith", "Csmith", []), ("yarpgen", "YARPGen", [("oversize", "demasiado grandes")])):
        d = get(s, key) or {}
        ok = None
        if num(d.get("mismatch")) and num(d.get("cincel_crash")):
            ok = d["mismatch"] == 0 and d["cincel_crash"] == 0
        parts = ["%s semillas" % fmt_int(d.get("seeds")),
                 "%s diferencias" % fmt_int(d.get("mismatch")),
                 "%s fallas de cincel" % fmt_int(d.get("cincel_crash")),
                 "%s tiempos agotados" % fmt_int(d.get("timeouts")),
                 "%s fallas de gcc" % fmt_int(d.get("gcc_fail"))]
        parts += ["%s %s" % (fmt_int(d.get(k2)), label) for k2, label in extra]
        rows.append([name, ", ".join(parts), "mismatch = 0 y cincel_crash = 0", yes_no(ok)])

    out.append(table(["Suite", "Resultado", "Criterio", "Cumple"], rows))
    out += ["", "Los criterios son los de la sección 7 del contrato; las omisiones de c-testsuite y de "
            "torture llevan su motivo (ver [LIMITATIONS.md](LIMITATIONS.md))."]
    return out


def projects_section(s):
    names = {"PASS": "pasa", "FAIL": "falla", "NOT RUN": "no corrió"}
    p = get(s, "projects") or {}
    rows = [[n, names.get(p.get(n), DASH)] for n in
            ["sqlite", "lua", "zlib", "bzip2", "libpng", "xz", "pcre2", "libyaml"]]
    out = ["", "### Proyectos reales", "",
           table(["Proyecto", "Suite propia compilada por cincel"], rows), ""]
    b = get(s, "bootstrap") or {}
    sha = b.get("stage2_sha256") or {}
    digests = [sha.get(r) for r in ("gcc", "clang", "tcc")]
    same = None
    if all(isinstance(d, str) and d for d in digests):
        same = len(set(digests)) == 1
    out += ["### Auto-compilación", "",
            table(["Raíz", "sha256 de la etapa 2"],
                  [[r, "`%s`" % sha[r] if isinstance(sha.get(r), str) and sha[r] else DASH]
                   for r in ("gcc", "clang", "tcc")]),
            "",
            "Punto fijo (etapa 2 = etapa 3 desde las tres raíces): %s. Etapas 2 idénticas entre raíces: %s." % (
                yes_no(b.get("fixpoint") if isinstance(b.get("fixpoint"), bool) else None), yes_no(same))]
    return out


# ------------------------------------------------------------------ performance

def cell(m, program, compiler):
    return get(m, "results", program, compiler) or {}


def median(values):
    if isinstance(values, list) and values and all(num(v) for v in values):
        return statistics.median(values)
    return None


def spread(values):
    if not (isinstance(values, list) and values and all(num(v) for v in values)):
        return DASH
    return "%s (%s–%s)" % (fmt(statistics.median(values), 3), fmt(min(values), 3), fmt(max(values), 3))


def times_tables(m, key, unit_note):
    header = ["Programa"] + [LABELS[c] for c in COMPILERS]
    values = [[p] + [spread(cell(m, p, c).get(key)) for c in COMPILERS] for p in PROGRAMS]
    ratios = []
    per_compiler = {c: [] for c in COMPILERS}
    for p in PROGRAMS:
        base = median(cell(m, p, BASE).get(key))
        row = [p]
        for c in COMPILERS:
            r = ratio(median(cell(m, p, c).get(key)), base)
            per_compiler[c].append(r)
            row.append(fmt(r, 2))
        ratios.append(row)
    ratios.append(["media geométrica"] + [fmt(geomean(per_compiler[c]) if all(
        num(x) for x in per_compiler[c]) else None, 2) for c in COMPILERS])
    return ["Mediana de 5 repeticiones en segundos (mínimo–máximo); %s" % unit_note, "",
            table(header, values), "",
            "Razón de medianas frente a gcc -O0 (menor es más rápido):", "",
            table(header, ratios)]


def single_tables(m, key, scale, digits, title):
    header = ["Programa"] + [LABELS[c] for c in COMPILERS]
    values, ratios = [], []
    per_compiler = {c: [] for c in COMPILERS}
    for p in PROGRAMS:
        base = cell(m, p, BASE).get(key)
        row_v, row_r = [p], [p]
        for c in COMPILERS:
            v = cell(m, p, c).get(key)
            row_v.append(fmt(v / scale, digits) if num(v) and scale != 1 else fmt_int(v))
            r = ratio(v, base)
            per_compiler[c].append(r)
            row_r.append(fmt(r, 2))
        values.append(row_v)
        ratios.append(row_r)
    ratios.append(["media geométrica"] + [fmt(geomean(per_compiler[c]) if all(
        num(x) for x in per_compiler[c]) else None, 2) for c in COMPILERS])
    return [title, "", table(header, values), "", "Razón frente a gcc -O0:", "", table(header, ratios)]


def counter_line(m, key, what):
    blk = get(m, key) or {}
    if blk.get("status") == 0:
        a, b = get(blk, "speedtest1", "cincel"), get(blk, "speedtest1", "gcc-O0")
        return "- %s de speedtest1: cincel -O2 %s, gcc -O0 %s; razón %s." % (
            what, fmt_int(a), fmt_int(b), fmt(ratio(a, b), 3))
    reason = blk.get("reason") or "sin datos"
    return "- %s de speedtest1: no medido (estado %s: %s)." % (what, fmt_int(blk.get("status")), reason)


def performance_section(m):
    mach = get(m, "machine") or {}
    tools = get(m, "tools") or {}
    mem = mach.get("mem_kib")
    out = ["", "### Rendimiento", "",
           "Máquina: %s, %s GiB de memoria, Linux %s." % (
               mach.get("cpu") or DASH, fmt(mem / 1048576.0, 1) if num(mem) else DASH,
               mach.get("kernel") or DASH),
           "Herramientas (primera línea de su `--version`):", ""]
    for t in ("cincel", "gcc", "clang", "tcc", "as", "ld", "glibc", "valgrind", "perf"):
        out.append("- %s: `%s`" % (t, tools.get(t) or DASH))
    out += ["",
            "Programas, cargas y compiladores fijos de la sección 8 del contrato; cada corrida "
            "comprueba su salida. Se publican mediana, mínimo y máximo.", "",
            "#### Tiempo de ejecución", ""]
    out += times_tables(m, "run_s", "una corrida de calentamiento descartada, con `taskset -c 2`.")
    out += ["",
            "Conclusión permitida: la comparación de tiempos de ejecución es *equivalente* (mismo "
            "programa fuente, misma entrada, misma máquina; la diferencia es de velocidad real). "
            + NO_EXTRAPOLATION, "",
            "#### Tiempo de compilación", ""]
    out += times_tables(m, "compile_s", "suma de compilar cada unidad a objeto, sin enlazar.")
    out += ["",
            "Conclusión permitida: la comparación de tiempos de compilación es *comparable*, no "
            "equivalente: cincel invoca `as` y tcc no. " + NO_EXTRAPOLATION, "",
            "#### Tamaño del ejecutable", ""]
    out += single_tables(m, "binary_bytes", 1, 0, "Bytes de una copia tras `strip --strip-all`:")
    out += ["",
            "Conclusión permitida: la comparación de tamaños es *comparable*. " + NO_EXTRAPOLATION, "",
            "#### Memoria del compilador", ""]
    out += single_tables(m, "compiler_maxrss_kib", 1024.0, 1,
                         "Memoria residente máxima del árbol de procesos del compilador, en MiB:")
    out += ["",
            "Conclusión permitida: la comparación de memoria es *comparable*. " + NO_EXTRAPOLATION, "",
            "#### Instrucciones y ciclos", "",
            counter_line(m, "instructions", "Instrucciones (cachegrind, `Ir`)"),
            counter_line(m, "perf_cycles_u", "Ciclos en espacio de usuario (`perf stat -e cycles:u`)"),
            "",
            "Conclusión permitida: la de los tiempos de ejecución (*equivalente*); el conteo de "
            "instrucciones es la cifra repetible. " + NO_EXTRAPOLATION]
    return out


# ------------------------------------------------------------------ main

def load(path):
    with open(path) as f:
        return json.load(f)


def render(measure, suites):
    lines = ["Generado por `scripts/readme.py` desde `results/suites.json` (`%s`) y "
             "`results/measure.json` (`%s`)." % (get(suites, "schema") or DASH, get(measure, "schema") or DASH),
             ""]
    lines += suites_section(suites)
    lines += projects_section(suites)
    lines += performance_section(measure)
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser(description="Regenerates the README results.")
    ap.add_argument("--results", default=os.path.join(ROOT, "results"))
    ap.add_argument("--readme", default=os.path.join(ROOT, "README.md"))
    args = ap.parse_args()
    try:
        measure = load(os.path.join(args.results, "measure.json"))
        suites = load(os.path.join(args.results, "suites.json"))
    except (OSError, ValueError) as e:
        print("readme.py: FAIL: %s" % e, file=sys.stderr)
        return 1
    with open(args.readme, encoding="utf-8") as f:
        text = f.read()
    b, e = text.find(BEGIN), text.find(END)
    if b < 0 or e < 0 or e < b:
        print("readme.py: FAIL: %s has no %s ... %s block" % (args.readme, BEGIN, END), file=sys.stderr)
        return 1
    new = text[:b + len(BEGIN)] + "\n" + render(measure, suites) + "\n" + text[e:]
    if new != text:
        tmp = args.readme + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            f.write(new)
        os.replace(tmp, args.readme)
    return 0


if __name__ == "__main__":
    sys.exit(main())
