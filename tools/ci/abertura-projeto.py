"""Projeto grande para medir a abertura (tools/ci/abertura.ps1): o demo de mixagem multiplicado.

python abertura-projeto.py <demo.wnl> <saida.wnl> [copias]
Cada cópia traz os 6 canais do demo (com a trilha de mixer e os efeitos de cada um), um padrão com as
notas e os passos deles e uma raia da playlist com o padrão do começo ao fim (32 blocos). Os samples
ficam em samples/ ao lado do .wnl, como no demo: quem chama copia os WAVs do kit para lá.
"""
import copy, json, sys

src, out = sys.argv[1], sys.argv[2]
copies = int(sys.argv[3]) if len(sys.argv) > 3 else 10
d = json.load(open(src, encoding="utf-8"))

base_channels, base_pattern = d["channels"], d["patterns"][0]
tracks = {t["id"]: t for t in d["mixer"]["tracks"]}
own = {c["output"] for c in base_channels}
shared = [t for t in d["mixer"]["tracks"] if t["id"] not in own]   # os retornos (reverb, delay) e o master ficam um só
channels, mixer, patterns, lanes, items = [], [], [], [], []

for k in range(copies):
    ids = {}
    for c in base_channels:
        ch = copy.deepcopy(c)
        ch["id"] = ids[c["id"]] = f"{c['id']}_{k:02d}"
        ch["name"] = f"{c['name']} {k + 1}"
        mx = copy.deepcopy(tracks[c["output"]])
        mx["id"] = ch["output"] = f"{c['output']}_{k:02d}"
        mx["name"], mx["autoFor"] = ch["name"], ch["id"]
        for i, fx in enumerate(mx.get("inserts", [])):
            fx["id"] = f"{fx['id']}_{k:02d}_{i}"
        channels.append(ch)
        mixer.append(mx)
    pt = copy.deepcopy(base_pattern)
    pt["id"], pt["name"] = f"pt_grande_{k:02d}", f"Parte {k + 1}"
    pt["lanes"] = {ids[c]: lane for c, lane in pt["lanes"].items() if c in ids}
    patterns.append(pt)
    lane = f"pl_{k + 1:02d}"
    lanes.append({"id": lane, "name": f"Parte {k + 1}"})
    items += [{"id": f"it_{k:02d}_{j:02d}", "kind": "pattern", "ref": pt["id"], "track": lane, "start": j * 3840, "length": 3840}
              for j in range(32)]

d["channels"], d["patterns"] = channels, patterns
d["mixer"]["tracks"] = mixer + shared
d["playlist"] = {"tracks": lanes, "items": items}
d["project"]["name"], d["project"]["currentPattern"] = "Projeto grande", patterns[0]["id"]
json.dump(d, open(out, "w", encoding="utf-8"), indent=1, ensure_ascii=False)
print(f"{out}: {len(channels)} canais, {len(mixer)} trilhas de mixer, "
      f"{sum(len(t.get('inserts', [])) for t in mixer)} efeitos, {len(items)} blocos")
