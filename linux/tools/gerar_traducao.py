#!/usr/bin/env python3
"""Gera src/traducao_en.inc a partir de i18n/en.tsv.

Cada linha do .tsv: texto em português <TAB> texto em inglês, os dois escritos como
no código C++ (\\n, \\t e \\" ficam como estão). Linhas vazias e com # são ignoradas.
Avisa os textos com T("...") no código que estão sem tradução.
"""
import pathlib
import re

raiz = pathlib.Path(__file__).resolve().parent.parent
pares = {}
for n, l in enumerate((raiz / "i18n" / "en.tsv").read_text(encoding="utf-8").splitlines(), 1):
    if not l.strip() or l.startswith("#"):
        continue
    pt, en = l.split("\t")
    pares[pt] = en
(raiz / "src" / "traducao_en.inc").write_text(
    "// gerado por tools/gerar_traducao.py a partir de i18n/en.tsv - não editar\n"
    "const Par PARES[] = {\n"
    + "\n".join(f'    {{"{pt}", "{en}"}},' for pt, en in pares.items())
    + "\n};\n", encoding="utf-8")
usados = set()
for f in (raiz / "src").glob("*.cpp"):
    usados |= set(re.findall(r'\bT\("((?:[^"\\]|\\.)*)"\)', f.read_text(encoding="utf-8")))
faltam = sorted(usados - pares.keys())
print(f"{len(pares)} traduções")
for s in faltam:
    print("SEM TRADUÇÃO:", s)
