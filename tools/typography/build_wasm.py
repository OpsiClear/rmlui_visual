# /// script
# requires-python = ">=3.10"
# dependencies = ["ziglang==0.14.1"]
# ///
"""Build the browser text engine with Zig's bundled WASI libc and libc++.

    uv run tools/typography/build_wasm.py [--check]
    uv run tools/typography/build_wasm.py --freetype build-dawn/_deps/freetype-src --harfbuzz build-dawn/harfbuzz-10.4.0 --sheenbidi build-dawn/SheenBidi-2.9.0.zip

By default fetch the same archives as the native build. For an offline build,
pass the original ZIPs or their extracted source directories instead.
"""
import argparse
import filecmp
import hashlib
import shutil
import subprocess
import sys
import tempfile
import urllib.request
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WORKBENCH = ROOT / "core/workbench"
UTF8PROC = ROOT / "third_party/utf8proc"
OUTPUT = ROOT / "web/src/workbench/typography/text_engine.wasm"

# Codeload repo and ref, input roots, archive SHA-256, SHA-256 of sorted (relative path, NUL, file SHA-256)
# records for the build inputs. Verify local source trees even when working offline.
FREETYPE = (
    "freetype/freetype", "534ad3456055ee1f65ecde3bcf22a656a31514d1", ("src", "include"),
    "fa3be35dcd192c98c29531ecea16ad4cbc24b4d24694f52db905c83fcc0e3fa5",
    "1252bdb4ef5d1815cc4b782fbbbf9873f3bde2a1c3942bd78b4265e74fb968f3",
)
HARFBUZZ = (
    "harfbuzz/harfbuzz", "refs/tags/10.4.0", ("src",),
    "1af1d03abfef15e556ba7bee2ef3b62643387836affffb66f458ce74dcbeba04",
    "28b40ac474a1a4626ef61d551681850ac95b49f52cc2f5a214515bc0b7117b07",
)
SHEENBIDI = (
    "Tehreer/SheenBidi", "refs/tags/v2.9.0", ("Source", "Headers"),
    "c690c3b2e249efe997bf23d7c3941268823df1bd31f28d19148fb5fc48dbd277",
    "0e91d15e44e9bf7a9e506dadd40219e428d8abb8cf877ea729dbfc208b365319",
)
FT_BASE = ("ftbase", "ftbitmap", "ftdebug", "ftinit", "ftmm", "ftsystem")
FT_MODULES = {
    "autofit": "FT_Module_Class, autofit_module_class",
    "truetype": "FT_Driver_ClassRec, tt_driver_class",
    "cff": "FT_Driver_ClassRec, cff_driver_class",
    "psaux": "FT_Module_Class, psaux_module_class",
    "psnames": "FT_Module_Class, psnames_module_class",
    "pshinter": "FT_Module_Class, pshinter_module_class",
    "sfnt": "FT_Module_Class, sfnt_module_class",
    "smooth": "FT_Renderer_Class, ft_smooth_renderer_class",
}
EXPORTS = (
    "malloc", "free", "rv_text_create", "rv_text_destroy", "rv_text_face", "rv_text_nominal",
    "rv_text_size", "rv_text_layout", "rv_text_raster", "rv_text_paint",
)


def sources(build, pin, local):
    repo, ref, roots, archive_hash, tree_hash = pin
    name = repo.split("/")[-1]
    if local and local.is_dir():
        digest = hashlib.sha256()
        files = (p.relative_to(local).as_posix() for root in roots
                 for p in (local / root).rglob("*") if p.is_file())
        for relative in sorted(files):
            data = (local / relative).read_bytes()
            digest.update(relative.encode() + b"\0")
            digest.update(hashlib.sha256(data).digest())
            # Only FreeType needs a private, writable copy.
            if name == "freetype":
                dest = build / name / relative
                dest.parent.mkdir(parents=True, exist_ok=True)
                dest.write_bytes(data)
        if digest.hexdigest() != tree_hash:
            sys.exit(f"{local}: expected unmodified {name} sources at {ref}")
        return build / name if name == "freetype" else local.resolve()

    if local is None:
        local = build / f"{name}.zip"
        url = f"https://codeload.github.com/{repo}/zip/{ref}"
        with urllib.request.urlopen(url, timeout=60) as response, local.open("wb") as dest:
            shutil.copyfileobj(response, dest)
    digest = hashlib.sha256()
    with local.open("rb") as archive:
        for chunk in iter(lambda: archive.read(1024 * 1024), b""):
            digest.update(chunk)
        if digest.hexdigest() != archive_hash:
            sys.exit(f"{local}: expected {name} {ref} ZIP with SHA-256 {archive_hash}")
        with zipfile.ZipFile(archive) as package:
            folder = f"{name}-{ref.split('/')[-1].removeprefix('v')}"
            prefixes = tuple(f"{folder}/{root}/" for root in roots)
            package.extractall(build, (p for p in package.namelist() if p.startswith(prefixes)))
    return build / folder


def configure_freetype(ft):
    config = ft / "include/freetype/config"
    modules = "".join(f"FT_USE_MODULE( {entry} )\n" for entry in FT_MODULES.values())
    (config / "ftmodule.h").write_text(modules, encoding="utf-8")
    # Fonts arrive as memory-backed SFNTs. Keep the native hinting, variation,
    # cmap and grayscale options, but don't pull in host files or the environment.
    with (config / "ftoption.h").open("a", encoding="utf-8") as options:
        options.write("""
#define FT_CONFIG_OPTION_DISABLE_STREAM_SUPPORT
#undef FT_CONFIG_OPTION_ENVIRONMENT_PROPERTIES
#undef FT_CONFIG_OPTION_MAC_FONTS
#undef FT_CONFIG_OPTION_GUESSING_EMBEDDED_RFORK
#undef FT_CONFIG_OPTION_USE_LZW
#undef FT_CONFIG_OPTION_USE_ZLIB
#undef FT_CONFIG_OPTION_SVG
""")

    # Zig's WASI libc has no setjmp runtime. Port both non-local exits in this
    # module set to normal error returns, only in the temporary source tree.
    def patch(path, *edits):
        text = path.read_text(encoding="utf-8")
        for first, last, replacement in edits:
            start = text.index(first)
            end = text.index(last, start) + len(last)
            if callable(replacement):
                replacement = replacement(text[start:end])
            text = text[:start] + replacement + text[end:]
        path.write_text(text, encoding="utf-8", newline="\n")

    patch(config / "ftstdlib.h", ("#include <setjmp.h>", "/* same thing here */", ""))
    # Every FT_INVALID site in the selected modules is directly in a cmap
    # validator. Store the error separately from the valid cmap's return flags.
    patch(ft / "include/freetype/internal/ftvalid.h",
          ("    ft_jmp_buf", "/* used for exception handling      */", ""),
          ("  /* Sets the error field", "ft_validator_error( valid, FT_THROW( _error ) )",
           "#define FT_INVALID( _error ) return ( valid->error = FT_THROW( _error ) )"))
    patch(ft / "src/base/ftobjs.c", ("  FT_BASE_DEF( void )\n  ft_validator_error(", "\n  }", ""))
    patch(ft / "src/sfnt/ttcmap.c", ("if ( ft_setjmp(", "->jump_buffer) == 0 )", ""))

    # An exhausted cell pool is recoverable. Discard excess coverage until the
    # current segment ends, stop decomposition via its callback return code,
    # and let the original band bisection retry the band.
    patch(ft / "src/smooth/ftgrays.c",
          ("ft_jmp_buf  jump_buffer;", "jump_buffer;", "int overflow;"),
          ("cell = ras.cell_free++;", "ft_longjmp( ras.jump_buffer, 1 );", """if ( ras.cell_free == ras.cell_null )
      {
        ras.overflow = 1;
        ras.cell = ras.cell_null;
        return;
      }
      cell = ras.cell_free++;"""),
          ("gray_move_to( const FT_Vector*", "#ifdef STANDALONE_",
           lambda callbacks: callbacks.replace("return 0;", "return ras.overflow;")),
          ("if ( ft_setjmp( ras.jump_buffer", "== 0 )", "ras.overflow = 0;"),
          ("else\n    {\n      error = FT_THROW( Raster_Overflow );", "Raster_Overflow );",
           "if ( ras.overflow )\n    {\n      error = FT_THROW( Raster_Overflow );"))


def build_reactor(build, ft, hb, sb):
    configure_freetype(ft)
    # Use libc++'s overridable fatal diagnostic hook: trap rather than writing
    # to stderr. The browser reactor has no descriptors, not even stdio.
    (build / "abort.cpp").write_text("""#include <__verbose_abort>
_LIBCPP_BEGIN_NAMESPACE_STD
void __libcpp_verbose_abort(const char*, ...) { __builtin_trap(); }
_LIBCPP_END_NAMESPACE_STD
""", encoding="utf-8")
    subprocess.run([
        sys.executable, "-m", "ziglang", "build-exe", "-target", "wasm32-wasi",
        "-mexec-model=reactor", "-O", "ReleaseSmall", "-fstrip", "-lc++", "-lc",
        "--stack", "1048576", "--max-memory=268435456", "--export-memory",
        *(f"--export={symbol}" for symbol in EXPORTS), f"-femit-bin={OUTPUT.name}",
        "-cflags", "-std=c11", "-DNDEBUG", "-DFT2_BUILD_LIBRARY", "-I", ft / "include", "--",
        *(ft / f"src/base/{unit}.c" for unit in FT_BASE),
        *(ft / f"src/{module}/{module}.c" for module in FT_MODULES),
        "-cflags", "-std=c11", "-DNDEBUG", "-DUTF8PROC_STATIC", "--", UTF8PROC / "utf8proc.c",
        "-cflags", "-std=c11", "-DNDEBUG", "-DSB_CONFIG_UNITY", "-I", sb / "Headers", "--",
        sb / "Source/SheenBidi.c",
        "-cflags", "-std=c++17", "-fno-exceptions", "-fno-rtti", "-DNDEBUG",
        "-DHB_NO_MT", "-DHB_NO_MMAP", "-DHB_NO_SETLOCALE", "-DHB_NO_GETENV",
        "-DHB_NO_ATEXIT", "-DHB_NO_STDIO", "-DHB_NO_OPEN", "-DUTF8PROC_STATIC",
        # The optional tracing and self-verification paths format diagnostics
        # through libc stdio even when HarfBuzz file access is disabled.
        "-DHB_NO_BUFFER_MESSAGE", "-DHB_NO_BUFFER_SERIALIZE", "-DHB_NO_BUFFER_VERIFY",
        "-I", WORKBENCH / "include", "-I", ft / "include", "-I", hb / "src",
        "-I", sb / "Headers", "-I", UTF8PROC, "--",
        "abort.cpp", hb / "src/harfbuzz.cc", WORKBENCH / "src/text_engine.cpp",
    ], cwd=build, check=True)
    return build / OUTPUT.name


def require_no_imports(module):
    # WASI libc can legally link host calls even without --allow-undefined.
    # Inspect the import section, not symbol strings inside the font code.
    with module.open("rb") as wasm:
        def uleb():
            value = shift = 0
            while True:
                byte = wasm.read(1)[0]
                value |= (byte & 127) << shift
                if byte < 128:
                    return value
                shift += 7

        if wasm.read(8) != b"\0asm\x01\0\0\0":
            sys.exit("Expected a WebAssembly module")
        while section := wasm.read(1):
            size = uleb()
            if section == b"\x02":
                if uleb():
                    namespace = wasm.read(uleb()).decode()
                    symbol = wasm.read(uleb()).decode()
                    sys.exit(f"Unexpected browser engine import: {namespace}.{symbol}")
                return
            wasm.seek(size, 1)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--freetype", type=Path, help="Pinned FreeType source directory or ZIP")
    parser.add_argument("--harfbuzz", type=Path, help="Pinned HarfBuzz source directory or ZIP")
    parser.add_argument("--sheenbidi", type=Path, help="Pinned SheenBidi source directory or ZIP")
    parser.add_argument("--check", action="store_true", help="Require a byte-for-byte match without writing")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        build = Path(tmp)
        ft = sources(build, FREETYPE, args.freetype)
        hb = sources(build, HARFBUZZ, args.harfbuzz)
        sb = sources(build, SHEENBIDI, args.sheenbidi)
        module = build_reactor(build, ft, hb, sb)
        require_no_imports(module)
        if OUTPUT.is_file() and filecmp.cmp(module, OUTPUT, shallow=False):
            return
        if args.check:
            sys.exit(f"{OUTPUT.relative_to(ROOT)} is stale; run uv run tools/typography/build_wasm.py")
        OUTPUT.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(module, OUTPUT)


if __name__ == "__main__":
    main()
