import argparse
from pathlib import Path
import struct
import zipfile


WORLDS = ("Australia", "Island", "Mountain")
ENTITY = b"idlecamera_cinematic"
COMPONENT = b"camera"
SCENE = b"IdleCamera\\IdleCameraGarage.xml"
HEADER = struct.Struct("<5sII")


class EntityGroup:
    """Append a child to an FH3 BXML v2 entity group, preserving the stock node bytes."""

    def __init__(self, data):
        magic, count, size = HEADER.unpack_from(data)
        if magic != b"BXML\x02" or count > 65536 or size > len(data) - HEADER.size:
            raise ValueError("Unsupported entity-file header")
        self.index_width = 1 if count <= 255 else 2
        self.table = bytearray(data[HEADER.size:HEADER.size + size])
        self.nodes = data[HEADER.size + size:]
        self.strings = []
        offset = 0
        for _ in range(count):
            length, = struct.unpack_from("<H", self.table, offset)
            offset += 2
            self.strings.append(bytes(self.table[offset:offset + length]))
            offset += length
        if offset != size or self.nodes[:1] != b"\x01":
            raise ValueError("Unexpected BXML entity string table or root marker")

    def index(self, data, offset):
        index = int.from_bytes(data[offset:offset + self.index_width], "little")
        if index >= len(self.strings):
            raise ValueError("Invalid BXML string index")
        return self.strings[index], offset + self.index_width

    def string(self, value):
        if value in self.strings:
            index = self.strings.index(value)
        else:
            index = len(self.strings)
            if self.index_width == 1 and index >= 255:
                raise ValueError("Additional strings would require widening the stock tree")
            self.strings.append(value)
            self.table += struct.pack("<H", len(value)) + value
        return index.to_bytes(self.index_width, "little")

    def read_node(self, offset):
        flags = self.nodes[offset]
        name, offset = self.index(self.nodes, offset + 1)
        if flags not in (1, 3, 5, 7):
            raise ValueError(f"Unsupported BXML node flags {flags:#x}")
        attrs = {}
        if flags & 2:
            count = self.nodes[offset]
            offset += 1
            for _ in range(count):
                key, offset = self.index(self.nodes, offset)
                attrs[key], offset = self.index(self.nodes, offset)
        return flags, name, attrs, offset

    def end_node(self, offset, depth=0):
        if depth > 64:
            raise ValueError("BXML entity tree is too deep")
        flags, _, _, offset = self.read_node(offset)
        if flags & 4:
            count, = struct.unpack_from("<H", self.nodes, offset)
            offset += 2
            for _ in range(count):
                offset = self.end_node(offset, depth + 1)
        return offset

    def node(self, name, attrs, children=()):
        flags = 3 | (4 if children else 0)
        data = bytes([flags]) + self.string(name) + bytes([len(attrs)])
        for key, value in attrs:
            data += self.string(key) + self.string(value)
        if children:
            data += struct.pack("<H", len(children)) + b"".join(children)
        return data

    def add_camera(self):
        if ENTITY in self.strings:
            raise ValueError("Stock entity file already names an idle camera entity")
        flags, name, attrs, offset = self.read_node(1)
        if name != b"entity_group" or attrs.get(b"id") != b"track_route":
            raise ValueError("Expected the track_route entity group")
        if self.end_node(1) != len(self.nodes):
            raise ValueError("Unexpected data after the BXML entity tree")

        property_file = self.node(b"property", [(b"id", b"FileName"), (b"value", SCENE)])
        property_grid = self.node(b"property", [(b"id", b"SetGridIndex"), (b"value", b"false")])
        component = self.node(b"component", [(b"type", b"CutsceneComponent"), (b"id", COMPONENT)],
                              (property_file, property_grid))
        entity = self.node(b"entity", [(b"id", ENTITY)], (component,))
        count, tail = (struct.unpack_from("<H", self.nodes, offset)[0], offset + 2) if flags & 4 else (0, offset)
        nodes = self.nodes[:1] + bytes([flags | 4]) + self.nodes[2:offset]
        nodes += struct.pack("<H", count + 1) + self.nodes[tail:] + entity
        result = HEADER.pack(b"BXML\x02", len(self.strings), len(self.table)) + self.table + nodes
        parsed = EntityGroup(result)
        if parsed.end_node(1) != len(nodes):
            raise ValueError("Generated BXML entity tree did not validate")
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("game_mount", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    outputs = {}
    with zipfile.ZipFile(args.game_mount / "media" / "EntityModel.zip") as archive:
        for world in WORLDS:
            entry = archive.getinfo(f"Entities/{world}/entities_offline_freeroam.xml")
            if entry.file_size > 4 * 1024 * 1024:
                raise ValueError(f"Unexpectedly large entity file {entry.filename}")
            outputs[world] = EntityGroup(archive.read(entry)).add_camera()
    for world, data in outputs.items():
        path = args.output / world / "entities_offline_freeroam.xml"
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
        print(f"Prepared {path}")


if __name__ == "__main__":
    main()
