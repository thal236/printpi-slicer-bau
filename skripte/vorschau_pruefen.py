#!/usr/bin/env python3
"""Prüft die Vorschaubilder in .gcode.3mf-Dateien von printpi-slicer. Nur Standardbibliothek.

Aufruf: vorschau_pruefen.py <zielordner> <datei.gcode.3mf> [...]

Je Datei: Metadata/plate_1.png (512x512), plate_1_small.png (128x128), plate_no_light_1.png, top_1.png, pick_1.png
müssen da sein, RGBA, nicht leer und nicht ganz durchsichtig. Die Bilder werden nach <zielordner>/<name>/ kopiert
(zum Ansehen im Artefakt). Exit 1, wenn etwas fehlt.
"""
import os
import struct
import sys
import zipfile
import zlib

# Name -> (Breite, Höhe, kleinster Anteil sichtbarer Pixel)
BILDER = {
    "Metadata/plate_1.png": (512, 512, 0.02),
    "Metadata/plate_1_small.png": (128, 128, 0.02),
    "Metadata/plate_no_light_1.png": (512, 512, 0.02),
    "Metadata/top_1.png": (512, 512, 0.0002),
    "Metadata/pick_1.png": (512, 512, 0.0002),
}


def lies_png(daten):
    """PNG (8 Bit RGBA, ohne Interlacing) -> (breite, hoehe, bytearray RGBA von oben nach unten)."""
    if daten[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("kein PNG")
    pos, kopf, idat = 8, None, b""
    while pos + 8 <= len(daten):
        laenge, typ = struct.unpack(">I4s", daten[pos:pos + 8])
        inhalt = daten[pos + 8:pos + 8 + laenge]
        if typ == b"IHDR":
            kopf = struct.unpack(">IIBBBBB", inhalt)
        elif typ == b"IDAT":
            idat += inhalt
        pos += 12 + laenge
    if not kopf:
        raise ValueError("PNG ohne IHDR")
    breite, hoehe, tiefe, farbtyp, _, _, verschraenkt = kopf
    if tiefe != 8 or farbtyp != 6 or verschraenkt:
        raise ValueError(f"erwartet 8 Bit RGBA, ist Tiefe {tiefe}, Farbtyp {farbtyp}")
    if breite > 4096 or hoehe > 4096:
        raise ValueError("Bild zu groß")
    roh = zlib.decompress(idat)
    zeile_len = breite * 4
    if len(roh) != hoehe * (zeile_len + 1):
        raise ValueError("PNG-Daten haben die falsche Länge")
    aus = bytearray(hoehe * zeile_len)
    vor = bytearray(zeile_len)
    for y in range(hoehe):
        a = y * (zeile_len + 1)
        f = roh[a]
        z = bytearray(roh[a + 1:a + 1 + zeile_len])
        if f == 1:
            for i in range(4, zeile_len):
                z[i] = (z[i] + z[i - 4]) & 255
        elif f == 2:
            for i in range(zeile_len):
                z[i] = (z[i] + vor[i]) & 255
        elif f == 3:
            for i in range(zeile_len):
                z[i] = (z[i] + (((z[i - 4] if i >= 4 else 0) + vor[i]) >> 1)) & 255
        elif f == 4:
            for i in range(zeile_len):
                li = z[i - 4] if i >= 4 else 0
                ob = vor[i]
                lo = vor[i - 4] if i >= 4 else 0
                p = li + ob - lo
                pa, pb, pc = abs(p - li), abs(p - ob), abs(p - lo)
                z[i] = (z[i] + (li if pa <= pb and pa <= pc else ob if pb <= pc else lo)) & 255
        elif f != 0:
            raise ValueError(f"unbekannter PNG-Filter {f}")
        aus[y * zeile_len:(y + 1) * zeile_len] = z
        vor = z
    return breite, hoehe, aus


def pruefe(pfad, ziel):
    fehler = []
    name = os.path.basename(pfad).split(".")[0]
    print(f"### Vorschaubilder {name}")
    if not os.path.isfile(pfad):
        print(f"- FEHLER: Datei fehlt: {pfad}")
        return [f"{name}: Datei fehlt"]
    os.makedirs(os.path.join(ziel, name), exist_ok=True)
    with zipfile.ZipFile(pfad) as z:
        namen = set(z.namelist())
        for bild, (b_soll, h_soll, anteil_min) in BILDER.items():
            if bild not in namen:
                fehler.append(f"{name}: {bild} fehlt")
                print(f"- FEHLER: {bild} fehlt")
                continue
            if z.getinfo(bild).file_size > 8 * 1024 * 1024:
                fehler.append(f"{name}: {bild} zu groß")
                continue
            daten = z.read(bild)
            with open(os.path.join(ziel, name, os.path.basename(bild)), "wb") as d:
                d.write(daten)
            try:
                b, h, rgba = lies_png(daten)
            except (ValueError, zlib.error, struct.error) as e:
                fehler.append(f"{name}: {bild} nicht lesbar ({e})")
                print(f"- FEHLER: {bild} nicht lesbar ({e})")
                continue
            alpha = rgba[3::4]
            sichtbar = len(alpha) - alpha.count(0)
            farbig = sum(1 for i in range(0, len(rgba), 4) if rgba[i + 3] and (rgba[i] or rgba[i + 1] or rgba[i + 2]))
            anteil = sichtbar / max(1, len(alpha))
            ok = (b, h) == (b_soll, h_soll) and anteil >= anteil_min and anteil < 0.999 and farbig > 0
            print(f"- {'ok' if ok else 'FEHLER'}: {bild} {b}x{h}, {len(daten)} Byte, sichtbar {anteil * 100:.2f} %, "
                  f"farbige Pixel {farbig}")
            if (b, h) != (b_soll, h_soll):
                fehler.append(f"{name}: {bild} ist {b}x{h}, erwartet {b_soll}x{h_soll}")
            if anteil < anteil_min or farbig == 0:
                fehler.append(f"{name}: {bild} ist leer oder (fast) ganz durchsichtig")
            if anteil >= 0.999:
                fehler.append(f"{name}: {bild} hat keinen durchsichtigen Hintergrund")
        # Einträge in model_settings.config (Bambu Studio und Drucker finden die Bilder darüber)
        if "Metadata/model_settings.config" in namen:
            cfg = z.read("Metadata/model_settings.config").decode("utf-8", "replace")
            for schluessel in ("thumbnail_file", "thumbnail_no_light_file", "top_file", "pick_file"):
                if schluessel not in cfg:
                    fehler.append(f"{name}: {schluessel} fehlt in model_settings.config")
                    print(f"- FEHLER: {schluessel} fehlt in model_settings.config")
    return fehler


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    alle = []
    for pfad in sys.argv[2:]:
        alle += pruefe(pfad, sys.argv[1])
    print()
    print("**Vorschaubilder: " + ("FEHLER** – " + "; ".join(alle) if alle else "in Ordnung**"))
    return 1 if alle else 0


if __name__ == "__main__":
    sys.exit(main())
