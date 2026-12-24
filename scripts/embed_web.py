# Prepara la página web (web/index.html): mete dentro las piezas de assets/pieces y la comprime en src/web/page_data.h, que no va al
# repositorio. Lo ejecuta PlatformIO antes de compilar; a mano: python3 scripts/embed_web.py [salida.html]
import gzip, hashlib, os, re, sys

try:
    Import("env")
    ROOT = env.subst("$PROJECT_DIR")
except NameError:
    ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def build():
    out = ""
    for c in "wb":
        for p in "PNBRQK":
            svg = open(os.path.join(ROOT, "assets/pieces/cburnett", c + p + ".svg"), encoding="utf-8").read()
            body = re.search(r"<svg[^>]*>(.*)</svg>", svg, re.S)[1].strip()
            out += f'<symbol id="{c}{p}" viewBox="0 0 45 45">{body}</symbol>'
    html = open(os.path.join(ROOT, "web/index.html"), encoding="utf-8").read()
    assert html.count("<!--PIEZAS-->") == 1
    api = re.search(r"#define NET_API_VERSION (\d+)", open(os.path.join(ROOT, "include/version.h"), encoding="utf-8").read())[1]
    assert f"const API={api};" in html, "web/index.html habla otra versión de la API que include/version.h"
    return html.replace("<!--PIEZAS-->", out).encode()


def header(html):
    gz = gzip.compress(html, 9, mtime=0)
    tag = hashlib.sha256(html).hexdigest()[:12]
    data = "\n".join(",".join(str(b) for b in gz[i:i + 40]) + "," for i in range(0, len(gz), 40))
    return f'// Generado por scripts/embed_web.py a partir de web/index.html\n#pragma once\n#define PAGE_ETAG "\\"{tag}\\""\nstatic const unsigned char PAGE_GZ[{len(gz)}] = {{\n{data}\n}};\n', len(gz)


html = build()
if "env" not in globals() and len(sys.argv) > 1:
    open(sys.argv[1], "wb").write(html)
else:
    text, n = header(html)
    path = os.path.join(ROOT, "src/web/page_data.h")
    if not os.path.exists(path) or open(path, encoding="utf-8").read() != text:   # sin tocarla si no cambia: no se recompila
        open(path, "w", encoding="utf-8").write(text)
    print(f"[embed_web] página: {len(html)} bytes, {n} comprimida")
