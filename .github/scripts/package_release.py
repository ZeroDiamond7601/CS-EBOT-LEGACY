"""Package the current binaries in the original Legacy R12 layout."""

from argparse import ArgumentParser
from hashlib import sha256
from io import BytesIO
from pathlib import Path
from struct import unpack_from
from subprocess import run
from zipfile import ZIP_DEFLATED, ZipFile


TEMPLATE_SHA256 = "ccb4196baf6736e7bacdc7f21a6c86a02baabd994ae7c100e3e91f59094d3278"


def main():
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("template", type=Path, help="Original E-BOT.LEGACY.R12.zip")
    parser.add_argument("linux", type=Path, help="Built Linux i386 plugin")
    parser.add_argument("windows", type=Path, help="Built Windows x86 plugin")
    parser.add_argument("output", type=Path, help="Directory to write the two release archives")
    args = parser.parse_args()

    template = args.template.read_bytes()
    if sha256(template).hexdigest() != TEMPLATE_SHA256:
        parser.error("upstream R12 archive checksum mismatch")

    linux = args.linux.read_bytes()
    if len(linux) < 52 or linux[:7] != b"\x7fELF\x01\x01\x01" or unpack_from("<HH", linux, 16) != (3, 3):
        parser.error("Linux plugin must be a 32-bit i386 ELF shared object")

    windows = args.windows.read_bytes()
    if len(windows) < 64 or windows[:2] != b"MZ":
        parser.error("Windows plugin must be a 32-bit x86 PE DLL")
    pe_offset, = unpack_from("<I", windows, 60)
    if (
        pe_offset + 26 > len(windows)
        or windows[pe_offset:pe_offset + 6] != b"PE\0\0\x4c\x01"
        or not unpack_from("<H", windows, pe_offset + 22)[0] & 0x2000
        or unpack_from("<H", windows, pe_offset + 24)[0] != 0x010B
    ):
        parser.error("Windows plugin must be a 32-bit x86 PE DLL")

    replacements = {
        "ebot/dlls/ebot.so": linux,
        "ebot/dlls/ebot.dll": windows,
        "ebot/ebot.cfg": Path("configs/ebot.cfg").read_bytes(),
    }
    args.output.mkdir(parents=True, exist_ok=True)
    with (
        ZipFile(BytesIO(template)) as original,
        ZipFile(args.output / "E-BOT.LEGACY.R12.zip", "w", ZIP_DEFLATED) as addon,
    ):
        for entry in original.infolist():
            contents = replacements.get(entry.filename)
            if contents is None:
                contents = original.read(entry)
            addon.writestr(entry, contents)
        addon.write("LICENSE", "ebot/LICENSE")

    run(
        [
            "git", "archive", "--format=zip",
            "--output", str(args.output / "updated.source.code.zip"),
            "HEAD", "include", "project", "source", "configs", "tests", "README.md", "LICENSE",
        ],
        check=True,
    )


if __name__ == "__main__":
    main()
