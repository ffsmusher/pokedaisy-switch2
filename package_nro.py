"""Validate the Switch homebrew executable and create release assets."""
from hashlib import sha256
from pathlib import Path
from zipfile import ZipFile, ZIP_DEFLATED

dist = Path(__file__).resolve().parent / "dist"
nro = dist / "switch" / "pokedaisy" / "pokedaisy.nro"
data = nro.read_bytes()
offset = int.from_bytes(data[24:28], "little")
if data[16:20] != b"NRO0" or offset < 128 or data[offset:offset + 4] != b"ASET":
    raise SystemExit("Missing NRO header or asset section")

out = dist / "release"
out.mkdir(exist_ok=True)
raw = out / nro.name
raw.write_bytes(data)
archive = out / "PokeDaisy-Switch2-SD.zip"
entry = nro.relative_to(dist).as_posix()
with ZipFile(archive, "w", ZIP_DEFLATED) as z:
    z.write(nro, entry)
with ZipFile(archive) as z:
    if z.read(entry) != data:
        raise SystemExit("ZIP validation failed")
(out / "SHA256SUMS.txt").write_bytes("".join(
    f"{sha256(p.read_bytes()).hexdigest()}  {p.name}\n" for p in (raw, archive)
).encode("ascii"))
