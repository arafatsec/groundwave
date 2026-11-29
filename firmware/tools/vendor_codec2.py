"""Vendor the Codec2 speech codec (LGPL-2.1) into firmware/lib/codec2.

    git clone --depth 1 https://github.com/drowe67/codec2.git <dir>
    python firmware/tools/vendor_codec2.py <dir>

Copies only the speech-codec sources (no FreeDV modems), generates the
codebook tables that upstream builds with generate_codebook.c (ported here
to Python so no host C compiler is needed), and writes library.json.
Codec2 stays under its own licence (LGPL-2.1, see lib/codec2/COPYING);
the rest of Groundwave is MIT.
"""
import os
import re
import shutil
import struct
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEST = os.path.join(HERE, "..", "lib", "codec2")

SOURCES = [
    "codec2.c", "codec2_fft.c", "kiss_fft.c", "kiss_fftr.c", "lpc.c", "nlp.c",
    "postfilter.c", "sine.c", "interp.c", "lsp.c", "mbest.c", "newamp1.c",
    "phase.c", "quantise.c", "pack.c", "dump.c",
]
CODEBOOKS = {  # output file -> (array name, inputs), as in upstream src/CMakeLists.txt
    "codebook.c": ("lsp_cb", [f"lsp{i}.txt" for i in range(1, 11)]),
    "codebookd.c": ("lsp_cbd", [f"dlsp{i}.txt" for i in range(1, 11)]),
    "codebookjmv.c": ("lsp_cbjmv", ["lspjmv1.txt", "lspjmv2.txt", "lspjmv3.txt"]),
    "codebookge.c": ("ge_cb", ["gecb.txt"]),
    "codebooknewamp1.c": ("newamp1vq_cb", ["train_120_1.txt", "train_120_2.txt"]),
    "codebooknewamp1_energy.c": ("newamp1_energy_cb", ["newamp1_energy_q.txt"]),
}

HEADER = ("/* THIS IS A GENERATED FILE. Edit generate_codebook.c and its input */\n\n"
          "/*\n * This intermediary file and the files that used to create it are under \n"
          " * The LGPL. See the file COPYING.\n */\n\n#include \"defines.h\"\n\n")

NUM = re.compile(r"[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?")


def f32(x):
    return struct.unpack("f", struct.pack("f", x))[0]


def read_numbers(path):
    """Same scan as upstream get_float(): skip to a digit, '-' or '.', then strtod."""
    with open(path) as fh:
        text = fh.read()
    out, i = [], 0
    while True:
        while i < len(text) and not (text[i].isdigit() or text[i] in "-."):
            i += 1
        if i >= len(text):
            return out
        m = NUM.match(text, i)
        if not m:
            i += 1
            continue
        out.append(float(m.group(0)))
        i = m.end()


def gen_codebook(name, files, cbdir):
    lines = [HEADER]
    books = []
    for idx, fn in enumerate(files):
        nums = read_numbers(os.path.join(cbdir, fn))
        k, m = int(nums[0]), int(nums[1])
        vals = [f32(v) for v in nums[2:2 + k * m]]
        assert len(vals) == k * m, f"{fn}: expected {k * m} values, got {len(vals)}"
        books.append((fn, k, m))
        lines.append(f"  /* {fn} */\n#ifdef __EMBEDDED__\nstatic const float codes{idx}[] = {{\n#else\n"
                     f"static float codes{idx}[] = {{\n#endif\n")
        for j, v in enumerate(vals):
            lines.append("  %g" % v + ("," if j < len(vals) - 1 else ""))
            if (j + 1) % k == 0:
                lines.append("\n")
        lines.append("};\n")
    lines.append(f"\nconst struct lsp_codebook {name}[] = {{\n")
    for idx, (fn, k, m) in enumerate(books):
        log2m = int(round(__import__("math").log(m) / __import__("math").log(2)))
        lines.append(f"  /* {fn} */\n  {{\n    {k},\n    {log2m},\n    {m},\n    codes{idx}\n  }},\n")
    lines.append("  { 0, 0, 0, 0 }\n};\n")
    return "".join(lines)


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    repo = os.path.abspath(sys.argv[1])
    src = os.path.join(repo, "src")
    rev = subprocess.run(["git", "-C", repo, "rev-parse", "--short", "HEAD"], capture_output=True, text=True).stdout.strip()

    if os.path.isdir(DEST):
        shutil.rmtree(DEST)
    os.makedirs(os.path.join(DEST, "src", "codec2"))
    for f in os.listdir(src):
        if f.endswith(".h"):
            shutil.copy(os.path.join(src, f), os.path.join(DEST, "src", f))
    for f in SOURCES:
        shutil.copy(os.path.join(src, f), os.path.join(DEST, "src", f))
    for out, (name, files) in CODEBOOKS.items():
        with open(os.path.join(DEST, "src", out), "w", newline="\n") as fh:
            fh.write(gen_codebook(name, files, os.path.join(src, "codebook")))
    with open(os.path.join(DEST, "src", "codec2", "version.h"), "w", newline="\n") as fh:
        fh.write("#pragma once\n#define CODEC2_VERSION_MAJOR 1\n#define CODEC2_VERSION_MINOR 2\n"
                 "#define CODEC2_VERSION_PATCH 0\n#define CODEC2_VERSION \"1.2.0\"\n")
    shutil.copy(os.path.join(repo, "COPYING"), os.path.join(DEST, "COPYING"))
    with open(os.path.join(DEST, "README.md"), "w", newline="\n") as fh:
        fh.write(f"# Codec2 (vendored)\n\nSpeech codec by David Rowe, from https://github.com/drowe67/codec2 "
                 f"(commit {rev}).\nLicensed under the GNU LGPL 2.1 (see COPYING); not under Groundwave's MIT licence.\n\n"
                 "Only the speech-codec sources are included. The codebook tables are generated from upstream's\n"
                 "`src/codebook/*.txt` by `firmware/tools/vendor_codec2.py`. To update or replace this library,\n"
                 "re-run that script; the firmware links it as an ordinary PlatformIO library.\n")
    with open(os.path.join(DEST, "library.json"), "w", newline="\n") as fh:
        fh.write('{\n  "name": "codec2",\n  "version": "1.2.0",\n  "license": "LGPL-2.1",\n'
                 '  "frameworks": "*",\n  "platforms": "*",\n'
                 '  "build": {\n    "flags": ["-D__EMBEDDED__", "-O2", "-Wno-unused-variable", "-Wno-unused-function", '
                 '"-Wno-maybe-uninitialized", "-Wno-unused-but-set-variable"]\n  }\n}\n')
    print(f"codec2 {rev} vendored into {os.path.normpath(DEST)}")


if __name__ == "__main__":
    main()
