"""A minimal reader of Unreal Engine 5 editor (uncooked) .uasset packages: the name table, the exports and the tagged properties of an export.
Enough to read an animation sequence's AnimationDataModel (the raw per-bone keys); not a general UAsset library."""
import struct


class Package:
    def __init__(self, path):
        self.path = path
        self.d = open(path, "rb").read()
        self.o = 0
        self._summary()
        self._names()
        self._exports()

    # --- primitives ---
    def u32(self):
        v = struct.unpack_from("<I", self.d, self.o)[0]; self.o += 4; return v

    def i32(self):
        v = struct.unpack_from("<i", self.d, self.o)[0]; self.o += 4; return v

    def i64(self):
        v = struct.unpack_from("<q", self.d, self.o)[0]; self.o += 8; return v

    def f32(self):
        v = struct.unpack_from("<f", self.d, self.o)[0]; self.o += 4; return v

    def f64(self):
        v = struct.unpack_from("<d", self.d, self.o)[0]; self.o += 8; return v

    def u8(self):
        v = self.d[self.o]; self.o += 1; return v

    def fstr(self):
        n = self.i32()
        if n == 0:
            return ""
        if n < 0:
            s = self.d[self.o:self.o + (-n) * 2 - 2].decode("utf-16le"); self.o += (-n) * 2; return s
        s = self.d[self.o:self.o + n - 1].decode("latin1"); self.o += n; return s

    def fname(self):
        index = self.i32(); number = self.i32()
        name = self.names[index]
        return name if number == 0 else "%s_%d" % (name, number - 1)

    # --- structure ---
    def _summary(self):
        assert self.u32() == 0x9E2A83C1, "not a uasset"
        legacy = self.i32()
        assert legacy == -8, "legacy version %d" % legacy
        self.i32()
        self.ue4 = self.i32(); self.ue5 = self.i32(); self.i32()
        for _ in range(self.i32()):
            self.o += 20
        self.header_size = self.i32()
        self.fstr()
        self.flags = self.u32()
        self.name_count = self.i32(); self.name_offset = self.i32()
        self.i32(); self.i32()   # soft object paths
        if not (self.flags & 0x80000000):
            self.fstr()
        self.i32(); self.i32()   # gatherable text
        self.export_count = self.i32(); self.export_offset = self.i32()
        self.import_count = self.i32(); self.import_offset = self.i32()

    def _names(self):
        self.o = self.name_offset
        self.names = []
        for _ in range(self.name_count):
            self.names.append(self.fstr()); self.o += 4

    EXPORT_STRIDE = 96   # (UE 5.4's FObjectExport on disk)

    def _exports(self):
        self.exports = []
        for k in range(self.export_count):
            self.o = self.export_offset + k * self.EXPORT_STRIDE
            e = {}
            e["class"] = self.i32(); e["super"] = self.i32(); e["template"] = self.i32(); e["outer"] = self.i32()
            e["name"] = self.fname()
            e["flags"] = self.u32()
            e["size"] = self.i64(); e["offset"] = self.i64()
            self.exports.append(e)

    # --- tagged properties ---
    def properties(self, end):
        """The tagged properties from the current offset up to a None tag; values decoded as far as they are understood (others kept as bytes)."""
        result = {}
        while self.o < end:
            name = self.fname()
            if name == "None":
                break
            kind = self.fname()
            size = self.i32()
            self.i32()   # array index
            extra = {}
            if kind == "StructProperty":
                extra["struct"] = self.fname(); self.o += 16
            elif kind == "BoolProperty":
                extra["bool"] = self.u8()
            elif kind in ("ByteProperty", "EnumProperty"):
                extra["enum"] = self.fname()
            elif kind == "ArrayProperty":
                extra["inner"] = self.fname()
            elif kind in ("SetProperty", "MapProperty"):
                extra["inner"] = self.fname()
                if kind == "MapProperty":
                    extra["value"] = self.fname()
            if self.u8():   # has property guid
                self.o += 16
            start = self.o
            result[name] = self._value(kind, size, extra, start)
            self.o = start + size
        return result

    def _value(self, kind, size, extra, start):
        if kind == "IntProperty":
            return self.i32()
        if kind == "FloatProperty":
            return self.f32()
        if kind == "DoubleProperty":
            return self.f64()
        if kind == "NameProperty":
            return self.fname()
        if kind == "BoolProperty":
            return bool(extra["bool"])
        if kind == "StrProperty":
            return self.fstr()
        if kind == "ObjectProperty":
            return self.i32()
        if kind == "StructProperty":
            return {"_struct": extra["struct"], "_bytes": self.d[start:start + size], "_start": start}
        if kind == "ArrayProperty":
            return {"_array": extra["inner"], "_bytes": self.d[start:start + size], "_start": start, "_size": size}
        return self.d[start:start + size]
