# SPDX-License-Identifier: Apache-2.0

import argparse
from pathlib import Path
import struct


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("table", type=Path)
    parser.add_argument("header", type=Path)
    args = parser.parse_args()
    data = args.table.read_bytes()
    with args.header.open("w", encoding="ascii") as header:
        header.write("/* Generated from kemar_hrtf.bin. See NOTICE. */\n")
        header.write("static const int16_t kemar[][13][2][97] = {\n")
        for row in range(8):
            header.write("    {\n")
            for azimuth in range(13):
                header.write("        {\n")
                for ear in range(2):
                    offset = ((row * 13 + azimuth) * 2 + ear) * 194
                    words = struct.unpack_from("<97h", data, offset)
                    header.write("            {\n")
                    for start in range(0, len(words), 12):
                        header.write("                " + ", ".join(
                            str(word) for word in words[start:start + 12]) + ",\n")
                    header.write("            },\n")
                header.write("        },\n")
            header.write("    },\n")
        header.write("};\n")


if __name__ == "__main__":
    main()
