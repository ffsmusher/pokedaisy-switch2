"""Run with Python 3 from a fresh, recursive PokeDaisy 1.7.2 checkout in ounce-devkit."""
from pathlib import Path
import subprocess, sys
host = Path("linux/switch_host.c")
s = host.read_text(encoding="utf8")
a = s.index("/* ---- the CPU boost")
b = s.index("\n}", s.index("void pd_switch_boost(bool on) {", a))+2
new = s[:a] + """/* Leave clock management to Switch 2. */
void pd_switch_boost_check(void) {}
void pd_switch_boost(bool on) { (void)on; }
""" + s[b:]
assert "clkrstSetClockRate" not in new and "bool pd_switch_relaunch" in new
ci = Path("scripts/ci/switch.sh").read_text()
old = "cmake -S switch -B build/switch -DCMAKE_TOOLCHAIN_FILE=/opt/devkitpro/cmake/Switch.cmake"
assert ci.count(old)==1
ci = ci.replace(old,"aarch64-none-elf-cmake -S switch -B build/switch2").replace("build/switch/","build/switch2/").replace("build/switch -j","build/switch2 -j")
# A native-resolution GPU frame and software frame both have scale 1.
engine = Path("shared/src/commonMain/cpp/nds/pk_nds.cpp")
original = engine.read_text(encoding="utf8")
assert original.count("pk_nds_gl_scale() > 1") == 4
gpu = "extern bool pd_nx2_gpu_active();\n" + original.replace("pk_nds_gl_scale() > 1", "pd_nx2_gpu_active()")
if "--check" in sys.argv:
    print("Source transformations validated. No build attempted.")
    sys.exit()
for name in ("mgba","melonds","dsperate-lr","zlib"):
    if not any(Path("third_party",name).glob("[!.]*")):
        sys.exit("Missing recursive submodule: "+name)
try:
    engine.write_text(gpu,encoding="utf8")
    host.write_text(new,encoding="utf8")
    subprocess.run(["bash","-ec",'source "$DEVKITPRO/switch2vars.sh"\n'+ci],check=True)
finally:
    engine.write_text(original,encoding="utf8")
    host.write_text(s,encoding="utf8")
print("Built build/switch2/pokedaisy.nro")
