"""Build the port from pinned source archives with a local ounce-devkit image."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import urllib.request

root = Path(__file__).resolve().parent
cache = root / ".cache"
out = root / "dist"
cache.mkdir(exist_ok=True)
out.mkdir(exist_ok=True)
for name, (url, digest) in json.loads((root / "sources.json").read_text()).items():
    archive = cache / (name + ".tar.gz")
    if not archive.exists():
        temp = archive.with_suffix(".part")
        print("Downloading", name, flush=True)
        request = urllib.request.Request(url, headers={
            "User-Agent": "PokeDaisy-Switch2/1.7.2 (+https://github.com/ffsmusher/pokedaisy-switch2)"
        })
        with urllib.request.urlopen(request, timeout=120) as response, temp.open("wb") as f:
            shutil.copyfileobj(response, f)
        if hashlib.sha256(temp.read_bytes()).hexdigest() != digest:
            raise SystemExit(f"Download failed checksum verification for {name}")
        temp.replace(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise SystemExit(f"Checksum mismatch for {archive}")

steps = """
tar xzf /cache/source.tar.gz --strip-components=1
for dep in mgba zlib melonds-nx2 dsperate dsperate-lr nested; do
    dest=third_party/$dep
    if [ "$dep" = melonds-nx2 ]; then dest=third_party/melonds; fi
    if [ "$dep" = nested ]; then dest=third_party/dsperate-lr/DSperate; fi
    mkdir -p "$dest"
    tar xzf /cache/$dep.tar.gz --strip-components=1 -C "$dest"
done
cp -R /overlay/. .
python3 build-switch2.py
mkdir -p /out/switch/pokedaisy
cp build/switch2/pokedaisy.nro /out/switch/pokedaisy/pokedaisy.nro
"""
subprocess.run(["docker", "run", "--rm", "--network=none", "--pull=never",
                "-v", f"{cache}:/cache:ro", "-v", f"{root / 'overlay'}:/overlay:ro",
                "-v", f"{out}:/out", "-w", "/pd", "-e", "JOBS="+os.getenv("JOBS", "6"),
                "--entrypoint", "bash", os.getenv("OUNCE_IMAGE", "ounce-devkit:latest"),
                "-ec", steps], check=True)
