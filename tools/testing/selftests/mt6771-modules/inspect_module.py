#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Inspect an AArch64 module without loading it; no third-party packages needed."""
import argparse
import hashlib
import json
from pathlib import Path
import struct


class ELF:
    def __init__(self, data):
        self.data = data
        if data[:6] != b"\x7fELF\x02\x01":
            raise ValueError("expected a little-endian ELF64 object")
        h = struct.unpack_from("<16sHHIQQQIHHHHHH", data)
        if h[1:3] != (1, 183):
            raise ValueError("expected ET_REL / EM_AARCH64")
        off, size, count, names = h[6], h[11], h[12], h[13]
        if size != 64 or not 0 < names < count or off + size * count > len(data):
            raise ValueError("invalid section header table")
        self.sections = [dict(zip(
            ("name_offset", "type", "flags", "address", "offset", "size",
             "link", "info", "alignment", "entry_size"),
            struct.unpack_from("<IIQQQQIIQQ", data, off + size * i)))
            for i in range(count)]
        strings = self.payload(self.sections[names])
        for section in self.sections:
            section["name"] = self.string(strings, section["name_offset"])
        self.by_name = {section["name"]: section for section in self.sections}

    @staticmethod
    def string(data, offset):
        if not 0 <= offset < len(data):
            raise ValueError("string offset outside table")
        end = data.find(b"\0", offset)
        if end == -1:
            raise ValueError("unterminated ELF string")
        return data[offset:end].decode("utf-8", "replace")

    def payload(self, section):
        start, size = section["offset"], section["size"]
        if section["type"] == 8:
            raise ValueError("NOBITS section has no file payload")
        if start + size > len(self.data):
            raise ValueError("section outside file")
        return self.data[start:start + size]

    def section_data(self, name):
        section = self.by_name.get(name)
        return self.payload(section) if section else b""

    def symbols(self):
        table = self.by_name[".symtab"]
        if table["entry_size"] != 24 or table["size"] % 24:
            raise ValueError("invalid ELF64 symbol table")
        strings = self.payload(self.sections[table["link"]])
        symbols = []
        for name, info, other, index, value, size in struct.iter_unpack(
                "<IBBHQQ", self.payload(table)):
            symbols.append({"name": self.string(strings, name), "index": index,
                            "value": value, "size": size, "binding": info >> 4})
        return symbols


def inspect(path):
    data = path.read_bytes()
    elf = ELF(data)
    modinfo = elf.section_data(".modinfo").decode("utf-8", "replace").strip("\0").split("\0")
    undefined = sorted({s["name"] for s in elf.symbols() if s["index"] == 0 and s["name"]})
    versions = elf.section_data("__versions")
    # module.h: unsigned long crc + name[MAX_PARAM_PREFIX_LEN].
    # moduleparam.h: MAX_PARAM_PREFIX_LEN = 64 - sizeof(unsigned long).
    version_record_size = struct.calcsize("<Q56s")
    if len(versions) % version_record_size:
        raise ValueError("invalid legacy modversion record size")
    crcs = {}
    for crc, raw_name in struct.iter_unpack("<Q56s", versions):
        name = ELF.string(raw_name, 0)
        if name in crcs:
            raise ValueError("duplicate symbol version record: " + name)
        crcs[name] = f"0x{crc:08x}"
    result = {
        "sha256": hashlib.sha256(data).hexdigest(), "bytes": len(data),
        "modinfo": modinfo,
        "signed": data.endswith(b"~Module signature appended~\n"),
        "undefined_symbols": undefined,
        "version_section_present": "__versions" in elf.by_name,
        "version_records": crcs,
        "module_struct_bytes": elf.by_name[".gnu.linkonce.this_module"]["size"],
    }
    abi = elf.section_data(".module_abi")
    if abi:
        fields = ("marker", "module_size", "module_init_offset", "module_exit_offset",
                  "cred_size", "cred_uid_offset", "cred_security_offset",
                  "task_size", "task_cred_offset")
        values = struct.unpack("<9Q", abi)
        if values[0] != 0x4d544b4142490001:
            raise ValueError("invalid ABI probe marker")
        result["target_abi"] = dict(zip(fields[1:], values[1:]))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("module", type=Path)
    parser.add_argument("--symvers", type=Path)
    parser.add_argument("--require-target-probe", action="store_true")
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()
    report = inspect(args.module)
    if args.symvers:
        exports = {}
        for line in args.symvers.read_text().splitlines():
            fields = line.split()
            if len(fields) >= 3:
                exports[fields[1]] = int(fields[0], 16)
        report["not_in_target_exports"] = [n for n in report["undefined_symbols"] if n not in exports]
        report["crc_mismatches"] = [n for n, crc in report["version_records"].items()
                                    if n in exports and int(crc, 16) != exports[n]]
    if args.require_target_probe:
        assert not report["signed"], "target probe must be unsigned"
        assert "module_layout" in report["version_records"], "module_layout CRC missing"
        assert report["target_abi"]["module_size"] == report["module_struct_bytes"]
        assert any(s.startswith("vermagic=4.14.") for s in report["modinfo"])
        assert args.symvers and not report["not_in_target_exports"] and not report["crc_mismatches"]
        report["build_validation"] = "passed; runtime load/unload not yet tested"
    args.output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
