#!/usr/bin/env python3
"""Testmodelle für die Orca-Probe erzeugen (selbst erzeugt, keine Fremdlizenz). Nur Standardbibliothek.

Aufruf: modelle.py <ziel-ordner>
  wuerfel.stl   Würfel 20 mm (12 Dreiecke)
  mittel.stl    Pilz, rund 120 000 Dreiecke (~6 MB)
  gross.stl     Pilz, rund 1,9 Mio. Dreiecke (~96 MB), braucht Stützen unter dem Hut
  farben2.3mf, farben4.3mf, farben5.3mf   2/4/5 Würfel 15 mm nebeneinander, Würfel n mit Filament n
  farben2p.3mf, farben4p.3mf              dasselbe mit Plattenblock (Lage aus der Datei, kein Anordnen)
  farben3.3mf, farben13p.3mf   drei Würfel (Filament 1–3); zwei Würfel mit Filament 1 und 3, mit Plattenblock (pp2)
  stuetze.3mf   T-Stück (Säule 10 x 10 x 12, Platte 40 x 10 x 3 darauf, ragt beidseits 15 mm über): braucht Stützen
  gemalt.3mf    Würfel 15 mm mit Filament 1, Deckfläche mit Filament 2 gemalt (paint_color)
Die 3MF schreibt der vorhandene Erzeuger skripte/mehrfarbig_3mf.py (gemeinsam genutzt, unverändert).
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', 'skripte'))
sys.dont_write_bytecode = True  # kein __pycache__ in skripte/ anlegen
import mehrfarbig_3mf  # noqa: E402

ziel = sys.argv[1]
os.makedirs(ziel, exist_ok=True)

# ---------- Würfel ----------
v = [(0, 0, 0), (20, 0, 0), (20, 20, 0), (0, 20, 0), (0, 0, 20), (20, 0, 20), (20, 20, 20), (0, 20, 20)]
f = [(0, 2, 1), (0, 3, 2), (4, 5, 6), (4, 6, 7), (0, 1, 5), (0, 5, 4), (1, 2, 6), (1, 6, 5), (2, 3, 7), (2, 7, 6),
     (3, 0, 4), (3, 4, 7)]
with open(os.path.join(ziel, 'wuerfel.stl'), 'wb') as d:
    d.write(b'\0' * 80 + struct.pack('<I', len(f)))
    for a, b, c in f:
        d.write(struct.pack('<3f', 0, 0, 0))
        for i in (a, b, c):
            d.write(struct.pack('<3f', *v[i]))
        d.write(b'\0\0')


# ---------- Pilz als Rotationskörper (wie skripte/testmodelle.py) ----------
def pilz(datei, nt, nz):
    h = 50.0

    def radius(z):
        if z <= 28:
            return 10.0
        if z <= 36:
            return 10.0 + (z - 28) / 8 * 30.0
        t = min((z - 36) / 14, 1.0)
        return 40.0 * math.sqrt(max(1 - t * t, 0.0))

    zs = [h * i / nz for i in range(nz)]
    cos_t = [math.cos(2 * math.pi * j / nt) for j in range(nt)]
    sin_t = [math.sin(2 * math.pi * j / nt) for j in range(nt)]
    welle = [1 + 0.02 * math.sin(24 * 2 * math.pi * j / nt) for j in range(nt)]
    ringe = []
    for z in zs:
        r = radius(z)
        ringe.append([(r * welle[j] * cos_t[j], r * welle[j] * sin_t[j], z) for j in range(nt)])
    n_drei = 2 * nt * (nz - 1) + 2 * nt
    pack = struct.Struct('<12fH').pack
    with open(datei, 'wb') as o:
        o.write(b'printpi Testmodell Pilz'.ljust(80, b'\0') + struct.pack('<I', n_drei))
        puffer = []

        def dreieck(a, b, c):
            puffer.append(pack(0, 0, 0, *a, *b, *c, 0))
            if len(puffer) >= 100000:
                o.write(b''.join(puffer))
                puffer.clear()

        unten, spitze = (0.0, 0.0, 0.0), (0.0, 0.0, h)
        for j in range(nt):
            k = (j + 1) % nt
            dreieck(unten, ringe[0][k], ringe[0][j])
            for i in range(nz - 1):
                a, b, c, d = ringe[i][j], ringe[i][k], ringe[i + 1][k], ringe[i + 1][j]
                dreieck(a, b, c)
                dreieck(a, c, d)
            dreieck(ringe[-1][j], ringe[-1][k], spitze)
        o.write(b''.join(puffer))
    print(f'{os.path.basename(datei)}: {n_drei} Dreiecke, {os.path.getsize(datei) / 1e6:.1f} MB')


pilz(os.path.join(ziel, 'mittel.stl'), 300, 200)
pilz(os.path.join(ziel, 'gross.stl'), 1200, 800)


def mit_platte(quelle, datei, anzahl):
    """Kopie der 3MF mit Plattenblock in Metadata/model_settings.config (Platte 1 mit allen Objekten). Damit
    übernehmen printpi-slicer und das amtliche Programm die Lage aus der Datei, statt neu anzuordnen.
    Objekt n hat in mehrfarbig_3mf.py die Kennung 2n (Netz 2n-1)."""
    import zipfile
    block = ['  <plate>', '    <metadata key="plater_id" value="1"/>', '    <metadata key="plater_name" value=""/>',
             '    <metadata key="locked" value="false"/>']
    for n in range(1, anzahl + 1):
        block += ['    <model_instance>', f'      <metadata key="object_id" value="{2 * n}"/>',
                  '      <metadata key="instance_id" value="0"/>', f'      <metadata key="identify_id" value="{100 + n}"/>',
                  '    </model_instance>']
    block.append('  </plate>')
    with zipfile.ZipFile(quelle) as ein, zipfile.ZipFile(datei, 'w', zipfile.ZIP_DEFLATED) as aus:
        for name in ein.namelist():
            daten = ein.read(name)
            if name == 'Metadata/model_settings.config':
                text = daten.decode('utf-8')
                assert '</config>' in text
                daten = text.replace('</config>', '\n'.join(block) + '\n</config>').encode('utf-8')
            aus.writestr(name, daten)


for n in (2, 4, 5):
    mehrfarbig_3mf.schreibe(os.path.join(ziel, f'farben{n}.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in range(1, n + 1)])
for n in (2, 4):
    mit_platte(os.path.join(ziel, f'farben{n}.3mf'), os.path.join(ziel, f'farben{n}p.3mf'), n)
# ---------- pp2: Düsenfälle ----------
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'farben3.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in range(1, 4)])
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'farben13.3mf'), [[(0, 0, 0, 15, 15, 15, i)] for i in (1, 3)])
mit_platte(os.path.join(ziel, 'farben13.3mf'), os.path.join(ziel, 'farben13p.3mf'), 2)
mehrfarbig_3mf.schreibe(os.path.join(ziel, 'stuetze.3mf'), [[(15, 0, 0, 25, 10, 12, 1), (0, 0, 12, 40, 10, 15, 1)]])


def male_deckflaeche(quelle, datei, farbe):
    """Kopie der 3MF, in der die Dreiecke der Deckfläche (alle Ecken auf der größten Höhe) das Attribut paint_color
    tragen. Kodierung wie TriangleSelector::serialize: ungeteiltes Dreieck, Filament 1 = "4", 2 = "8", 3 = "0C", 4 = "1C"."""
    import re
    import zipfile
    with zipfile.ZipFile(quelle) as ein, zipfile.ZipFile(datei, 'w', zipfile.ZIP_DEFLATED) as aus:
        for name in ein.namelist():
            daten = ein.read(name)
            if name.endswith('.model'):
                text = daten.decode('utf-8')
                hoehen = [float(m) for m in re.findall(r'<vertex x="[^"]+" y="[^"]+" z="([^"]+)"/>', text)]
                oben = max(hoehen)

                def ersetze(m):
                    ecken = [int(m.group(i)) for i in (1, 2, 3)]
                    if all(hoehen[e] == oben for e in ecken):
                        ersetze.zahl += 1
                        return f'<triangle v1="{ecken[0]}" v2="{ecken[1]}" v3="{ecken[2]}" paint_color="{farbe}"/>'
                    return m.group(0)
                ersetze.zahl = 0
                text = re.sub(r'<triangle v1="(\d+)" v2="(\d+)" v3="(\d+)"/>', ersetze, text)
                assert ersetze.zahl == 2, ersetze.zahl
                daten = text.encode('utf-8')
            aus.writestr(name, daten)


mehrfarbig_3mf.schreibe(os.path.join(ziel, 'gemalt_roh.3mf'), [[(0, 0, 0, 15, 15, 15, 1)]])
male_deckflaeche(os.path.join(ziel, 'gemalt_roh.3mf'), os.path.join(ziel, 'gemalt.3mf'), '8')
os.remove(os.path.join(ziel, 'gemalt_roh.3mf'))
print('Modelle in', ziel)
